#include <video/sender.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <utility>

namespace video {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

// Text that moves stays readable from about this many bits for each pixel in a
// second. With less, a smaller picture looks better. See bench/results.md.
constexpr double kBitsPerPixel = 1;
// Going back to a larger size takes a whole frame, so do not go back and forth.
constexpr double kBeforeLarger = 1.5;
constexpr double kSizes[]{1, 2.0 / 3, 1.0 / 2, 1.0 / 3};

// Once a picture stops changing it is sent again for a while, with much more
// room for each frame. That makes it sharp within half a second. Only after the
// rate was too low for what changed, which is when a second took more than this
// share of it. Otherwise it is sharp already.
constexpr double kNotSharpFrom = 0.3;
constexpr auto kSharpenFor = 1s;
// So that a moving picture does not wait for this.
constexpr auto kSharpenAfter = 50ms;
constexpr double kSharpenFaster = 8;

// Encoders want even sizes, because colours are stored for two by two pixels.
int even(const double value) {
  return static_cast<int>(std::lround(value / 2)) * 2;
}

double scaleFor(const Size picture, const double bytesPerSecond, const double now) {
  const double pixels = static_cast<double>(picture.width) * picture.height;
  for (const double scale : kSizes) {
    const double needed = pixels * scale * scale * kBitsPerPixel / 8;
    if (bytesPerSecond >= needed * (scale > now ? kBeforeLarger : 1)) {
      return scale;
    }
  }
  return *std::prev(std::end(kSizes));
}

} // namespace

struct Sender::State {
  State(const int perSecond, std::function<void()> callback)
      : framesPerSecond{perSecond}, onFrame{std::move(callback)} {}

  const int framesPerSecond;
  const std::function<void()> onFrame;

  std::mutex mutex;
  std::condition_variable changed;
  bool stopping{};
  std::optional<Picture> picture;
  bool isNew{}; // Not encoded yet.
  Clock::time_point shownAt;
  Clock::time_point encodedAt;
  Clock::time_point tryAgainAt;
  bool wantsWhole{};
  double bytesPerSecond{};
  std::size_t unsent{};
  std::optional<Made> made; // Not taken yet.
  double spent{};           // Bytes of new pictures lately. Halves in a second.
  bool isSharp{};

  // Only used by the thread.
  std::optional<Encoder> encoder;
  Size encoderFor;
  double scale{1};
  Clock::duration encodingTook{};

  std::thread thread;

  [[nodiscard]] Clock::duration frameTime() const { return Clock::duration{1s} / framesPerSecond; }

  // While one frame is made the last of the one before can leave.
  [[nodiscard]] bool hasRoom() const {
    return bytesPerSecond > 0 && !made &&
           static_cast<double>(unsent) <=
               bytesPerSecond * std::chrono::duration<double>{encodingTook}.count();
  }
  // When to encode something. Never if there is nothing to do.
  [[nodiscard]] Clock::time_point due() const {
    if (!picture || !hasRoom()) {
      return Clock::time_point::max();
    }
    if (isNew || wantsWhole) {
      return tryAgainAt;
    }
    // The network got faster since it was sent.
    if (scaleFor(picture->size(), bytesPerSecond, scale) > scale) {
      return encodedAt + frameTime();
    }
    if (isSharp) {
      return Clock::time_point::max();
    }
    const auto next = std::max(shownAt + kSharpenAfter, encodedAt + frameTime());
    return next < shownAt + kSharpenFor ? next : Clock::time_point::max();
  }

  void run() {
    std::unique_lock lock{mutex};
    while (!stopping) {
      if (const auto at = due(); at > Clock::now()) {
        // Some systems cannot wait for the end of time.
        changed.wait_until(lock, std::min(at, Clock::now() + 1h));
        continue;
      }
      const auto current = *picture;
      const bool wasNew = std::exchange(isNew, false);
      const bool whole = std::exchange(wantsWhole, false);
      const double rate = bytesPerSecond;
      const auto shown = wasNew ? std::optional{shownAt} : std::nullopt;
      const std::chrono::duration<double> since = Clock::now() - encodedAt;
      encodedAt = Clock::now();

      lock.unlock();
      auto frame = encode(current, rate, wasNew, whole);
      lock.lock();
      if (!frame || frame->bytes.empty()) {
        // Try this one again, unless there is a newer one by then.
        isNew |= wasNew;
        wantsWhole |= whole || !frame;
        tryAgainAt = Clock::now() + frameTime();
        continue;
      }
      spent *= std::exp2(-since.count());
      if (wasNew) {
        spent += static_cast<double>(frame->bytes.size());
        isSharp = !frame->whole && spent < rate * kNotSharpFrom;
      }
      made = Made{std::move(*frame), shown};
      lock.unlock();
      onFrame();
      lock.lock();
    }
  }

  void makeEncoder(const Size size) {
    encoder = Encoder::make(Codec::hevc, size, framesPerSecond);
    if (!encoder) {
      encoder = Encoder::make(Codec::h264, size, framesPerSecond);
    }
  }

  std::optional<Frame> encode(const Picture& current, const double rate, const bool wasNew,
                              const bool whole) {
    const auto start = Clock::now();
    const double wanted = scaleFor(current.size(), rate, scale);
    if (!encoder || wanted != scale || encoderFor != current.size()) {
      scale = wanted;
      encoderFor = current.size();
      makeEncoder({even(encoderFor.width * scale), even(encoderFor.height * scale)});
    }
    auto frame = encoder ? encoder->encode(current, rate * (wasNew ? 1 : kSharpenFaster), whole)
                         : std::nullopt;
    if (!frame) {
      encoder.reset();
    }
    encodingTook = Clock::now() - start;
    return frame;
  }
};

Sender::Sender(const int framesPerSecond, std::function<void()> onFrame)
    : state_{std::make_unique<State>(framesPerSecond, std::move(onFrame))} {
  state_->thread = std::thread{[&state = *state_] { state.run(); }};
}
Sender::~Sender() {
  if (state_) {
    {
      const std::lock_guard lock{state_->mutex};
      state_->stopping = true;
    }
    state_->changed.notify_one();
    state_->thread.join();
  }
}
Sender::Sender(Sender&&) noexcept = default;
Sender& Sender::operator=(Sender&&) noexcept = default;

void Sender::show(Picture picture) {
  const std::lock_guard lock{state_->mutex};
  state_->picture = std::move(picture);
  state_->isNew = true;
  state_->shownAt = Clock::now();
  state_->changed.notify_one();
}

void Sender::sendWhole() {
  const std::lock_guard lock{state_->mutex};
  state_->wantsWhole = state_->picture.has_value();
  state_->changed.notify_one();
}

std::optional<Sender::Made> Sender::take() {
  const std::lock_guard lock{state_->mutex};
  return std::exchange(state_->made, std::nullopt);
}

void Sender::setRoom(const double bytesPerSecond, const std::size_t unsent) {
  const std::lock_guard lock{state_->mutex};
  state_->bytesPerSecond = bytesPerSecond;
  state_->unsent = unsent;
  if (state_->hasRoom()) {
    state_->changed.notify_one();
  }
}

} // namespace video
