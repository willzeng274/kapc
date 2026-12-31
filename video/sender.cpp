#include <video/sender.hpp>

#include <journal/journal.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <numbers>
#include <thread>
#include <utility>

namespace video {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

// Text that moves stays readable from about this many bits for each pixel in a
// second. With less, a smaller picture looks better. See bench/results.md.
constexpr double kBitsPerPixel = 1;
// With more than that text is sharp sooner, and with less it only is after a moment.
constexpr double kInHurry = 1;
constexpr double kInNoHurry = 0.5;
// Never more than this in a hurry, however fast the network is. On Wi-Fi everything takes
// turns, so the mouse waits for the video. It took 16 ms up to here, as without any video,
// and 31 ms with three times as much, which looks the same while something moves.
constexpr double kMostInHurry = 1.5;
// How much more a pixel seems to need, each time that there were too few pictures,
// and how that is forgotten with each one that was in time.
constexpr double kTooFew = 1.5;
constexpr double kInTime = 0.998;
constexpr double kMostTooFew = 16;
// Nobody knows at first how fast the network is, so what is late then says nothing.
constexpr auto kUnknownFor = 3s;
// The network is full when what moves takes this much of it.
constexpr double kFull = 0.7;
// Going back to a larger size takes a whole frame, so do not go back and forth.
constexpr double kBeforeLarger = 1.5;
// When a larger size did not last this long, the next try waits, twice as long each time.
constexpr auto kLasts = 2s;
constexpr Clock::duration kMostPatience = 32s;
constexpr double kSizes[]{1, 2.0 / 3, 1.0 / 2, 1.0 / 3};

// What does not move is sent as large as it is, however slow the network. It stays so while
// little changes, as when someone types, and gets smaller once that needs this much of the rate.
constexpr auto kStillAfter = 200ms;
constexpr double kMoving = 0.5;

// Once a picture stops changing it is sent again for a while, with much more
// room for each frame. That makes it sharp within half a second. Only after the
// rate was too low for what changed, which is when a second took more than this
// share of it. Otherwise it is sharp already.
constexpr double kNotSharpFrom = 0.3;
constexpr auto kSharpenFor = 1s;
// A slow network needs longer. It is over when so many frames in a row use less than this much
// of their room, because then there is nothing left to add. After a large one an encoder saves for
// some of them, so a few say nothing.
constexpr auto kSharpenForMost = 10s;
constexpr double kNothingLeft = 0.1;
constexpr int kMostSmall = 30;
// So that a moving picture does not wait for this.
constexpr auto kSharpenAfter = 50ms;
constexpr double kSharpenFaster = 8;
// A whole frame blocks a slow network, so it is a rough one. Those after it make it sharp.
constexpr double kWholeShare = 0.3;
// Whoever wants to look at it closely waits for so many of them.
constexpr int kUntilSharp = 5;
// Someone notices this.
constexpr auto kLongWait = 300ms;

// Encoders want even sizes, because colours are stored for two by two pixels.
int even(const double value) {
  return static_cast<int>(std::lround(value / 2)) * 2;
}

} // namespace

struct Sender::State {
  State(const Quality& wanted, std::function<void()> callback)
      : quality{wanted}, onFrame{std::move(callback)} {}

  const Quality quality;
  const std::function<void()> onFrame;

  std::mutex mutex;
  std::condition_variable changed;
  bool stopping{};
  std::optional<Picture> picture;
  bool isNew{}; // Not encoded yet.
  bool isEncodingNew{};
  bool wasWhole{};            // The last frame.
  int rough{};                // Frames until it is about as sharp as it gets.
  bool isLate{};              // There was another one before it that was not encoded.
  Clock::time_point newSince; // When nothing new was left to encode any more.
  bool inHurry{};
  double tooFew{1};
  Clock::time_point newEncodedAt;
  std::optional<Clock::time_point> firstAt;
  Clock::time_point shownAt;
  double shownLately{}; // How many until then. Halves in a second.
  Clock::time_point encodedAt;
  Clock::time_point tryAgainAt;
  bool wantsWhole{};
  double bytesPerSecond{};
  std::size_t unsent{};
  std::optional<Made> made; // Not taken yet.
  double spent{};           // Bytes of new pictures lately. Halves in a second.
  double moved{};           // The same without whole frames.
  bool isSharp{};
  bool isStill{}; // Sent as large as it is.
  int small{};    // Frames in a row that made this picture hardly any sharper.

  // Only used by the thread.
  std::optional<Encoder> encoder;
  bool isBegun{}; // It made a frame.
  Size encoderFor;
  double scale{1};
  Clock::time_point grewAt;
  Clock::time_point growsAfter;
  Clock::duration patience{};
  Clock::duration encodingTook{};

  std::thread thread;

  [[nodiscard]] Clock::duration frameTime() const {
    return Clock::duration{1s} / quality.perSecond;
  }

  // Lately. An average whose weights halve in a second.
  [[nodiscard]] double shownPerSecond() const {
    const std::chrono::duration<double> since = Clock::now() - shownAt;
    return shownLately * std::exp2(-since.count()) * std::numbers::ln2;
  }

  [[nodiscard]] double scaleFor(const Size size) const {
    const double fits = fit(size);
    if (isStill) {
      return fits;
    }
    const double pixels = static_cast<double>(size.width) * size.height;
    // Of a few pictures a second each may take more, for example while someone types.
    const double share = std::min(shownPerSecond() / quality.leastPerSecond, 1.0);
    const double bits = kBitsPerPixel * (inHurry ? kInHurry : kInNoHurry) * tooFew * share;
    const bool mayGrow = Clock::now() >= growsAfter;
    for (const double part : kSizes) {
      const double wanted = part * fits;
      if (wanted > scale && !mayGrow) {
        continue;
      }
      const double needed = pixels * wanted * wanted * bits / 8;
      if (bytesPerSecond >= needed * (wanted > scale ? kBeforeLarger : 1)) {
        return wanted;
      }
    }
    return *std::prev(std::end(kSizes)) * fits;
  }

  // As large as the viewer wants it at most.
  [[nodiscard]] double fit(const Size size) const {
    return std::min({1.0, static_cast<double>(quality.largest.width) / size.width,
                     static_cast<double>(quality.largest.height) / size.height});
  }

  // A picture that is smaller now may use as much as the largest. Otherwise so little is
  // sent that nobody finds out when the network has room for the largest again.
  [[nodiscard]] double rateFor(const Size size) const {
    const double pixels = fit(size) * size.width * fit(size) * size.height;
    return inHurry ? std::min(bytesPerSecond, pixels * kBitsPerPixel * kMostInHurry / 8)
                   : bytesPerSecond;
  }

  // Whoever looks sees an old screen for as long.
  void noteWait(const Clock::duration waited) const {
    if (waited >= kLongWait) {
      journal::write("picture_waited", {{"ms", waited},
                                        {"unsent_bytes", unsent},
                                        {"room_kbps", std::llround(bytesPerSecond * 8 / 1000)}});
    }
  }

  void noteSize(const Size size, const double wanted) const {
    if (encoder && wanted != scale && encoderFor == size) {
      journal::write("picture_resized",
                     {{"from", std::llround(size.width * scale)},
                      {"to", std::llround(size.width * wanted)},
                      {"room_kbps", std::llround(bytesPerSecond * 8 / 1000)},
                      {"used_kbps", std::llround(moved * std::numbers::ln2 * 8 / 1000)},
                      {"too_few", std::llround(tooFew * 100)}});
    }
  }

  void learnFrom(const double wanted, const Clock::time_point now) {
    if (wanted > scale) {
      grewAt = isStill ? Clock::time_point{} : now;
    } else if (wanted < scale) {
      const auto lasted = now - grewAt;
      if (lasted < kLasts) {
        patience = std::clamp<Clock::duration>(patience * 2, kLasts, kMostPatience);
      } else if (lasted > kMostPatience) {
        patience = {};
      }
      growsAfter = now + patience;
    }
  }

  // Counts how many pictures the network has room for. Where packets get lost, pictures are late
  // too, but as long as they do not fill the network, smaller ones would only look worse. They can
  // even take more, because what scrolls does not move by whole pixels any more.
  //
  // A whole frame takes long on a slow network, and each new size begins with one. If that counted,
  // one change would lead to the next.
  void noteNew(const Clock::time_point now) {
    firstAt = firstAt.value_or(now);
    const bool isTooFew = isLate && !wasWhole && now - *firstAt > kUnknownFor &&
                          now - newEncodedAt > Clock::duration{1s} / quality.leastPerSecond &&
                          moved * std::numbers::ln2 > bytesPerSecond * kFull;
    tooFew = std::clamp(tooFew * (isTooFew ? kTooFew : kInTime), 1.0, kMostTooFew);
    newEncodedAt = now;
    isLate = false;
  }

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
    if (scaleFor(picture->size()) > scale) {
      return encodedAt + frameTime();
    }
    if (scale < fit(picture->size())) {
      return std::max(shownAt + kStillAfter, encodedAt + frameTime());
    }
    if (isSharp) {
      return Clock::time_point::max();
    }
    const auto next = std::max(shownAt + kSharpenAfter, encodedAt + frameTime());
    const auto most = small < kMostSmall ? kSharpenForMost : kSharpenFor;
    return next < shownAt + most ? next : Clock::time_point::max();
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
      const auto shown = wasNew ? std::optional{shownAt} : std::nullopt;
      const std::chrono::duration<double> since = Clock::now() - encodedAt;
      encodedAt = Clock::now();
      if (wasNew) {
        noteWait(encodedAt - newSince);
        noteNew(encodedAt);
        isStill &= spent < bytesPerSecond * kMoving;
      } else if (!isStill && !whole && encodedAt >= shownAt + kStillAfter) {
        isStill = true;
        spent = 0; // What moved before says nothing about what comes now.
      }
      const bool grows = !wasNew && scaleFor(current.size()) > scale;
      const double wanted = scaleFor(current.size());
      const double rate = rateFor(current.size());

      noteSize(current.size(), wanted);
      learnFrom(wanted, encodedAt);
      isEncodingNew = wasNew;
      lock.unlock();
      const auto start = Clock::now();
      // A larger one is a whole frame, which takes long enough as it is.
      auto frame = encode(current, wanted, wasNew || grows ? rate : rate * kSharpenFaster, whole);
      const auto took = Clock::now() - start;
      lock.lock();
      encodingTook = took;
      isEncodingNew = false;
      if (!frame || frame->bytes.empty()) {
        // Try this one again, unless there is a newer one by then.
        isNew |= wasNew;
        wantsWhole |= whole || !frame;
        tryAgainAt = Clock::now() + frameTime();
        continue;
      }
      spent *= std::exp2(-since.count());
      moved *= std::exp2(-since.count());
      const auto bytes = static_cast<double>(frame->bytes.size());
      wasWhole = frame->whole;
      rough = frame->whole ? kUntilSharp : wasNew ? rough : std::max(rough - 1, 0);
      if (wasNew) {
        spent += bytes;
        moved += frame->whole ? 0 : bytes;
        isSharp = spent < rate * kNotSharpFrom;
      }
      isSharp &= !frame->whole; // Also one of a picture that was shown before, but smaller.
      const double room = rate * kSharpenFaster / quality.perSecond;
      small = wasNew || bytes > room * kNothingLeft ? 0 : small + 1;
      made = Made{std::move(*frame), shown};
      lock.unlock();
      onFrame();
      lock.lock();
    }
  }

  void makeEncoder(const Size size) {
    isBegun = false;
    encoder = Encoder::make(Codec::hevc, size, {quality.perSecond, quality.leastPerSecond});
    if (!encoder) {
      encoder = Encoder::make(Codec::h264, size, {quality.perSecond, quality.leastPerSecond});
    }
  }

  std::optional<Frame> encode(const Picture& current, const double wanted, const double rate,
                              const bool whole) {
    if (!encoder || wanted != scale || encoderFor != current.size()) {
      scale = wanted;
      encoderFor = current.size();
      makeEncoder({even(encoderFor.width * scale), even(encoderFor.height * scale)});
    }
    const bool isWhole = whole || !isBegun;
    isBegun = true;
    auto frame = encoder ? encoder->encode(current, isWhole ? rate * kWholeShare : rate, whole)
                         : std::nullopt;
    if (!frame) {
      encoder.reset();
    }
    return frame;
  }
};

Sender::Sender(const Quality& quality, std::function<void()> onFrame)
    : state_{std::make_unique<State>(quality, std::move(onFrame))} {
  state_->thread = std::thread{[&state = *state_] { state.run(); }};
}
Sender::~Sender() {
  if (state_) {
    {
      const std::scoped_lock lock{state_->mutex};
      state_->stopping = true;
    }
    state_->changed.notify_one();
    state_->thread.join();
  }
}
Sender::Sender(Sender&&) noexcept = default;
Sender& Sender::operator=(Sender&&) noexcept = default;

void Sender::show(Picture picture) {
  const std::scoped_lock lock{state_->mutex};
  state_->picture = std::move(picture);
  if (state_->isNew) {
    state_->isLate = true;
  } else {
    state_->newSince = Clock::now();
  }
  state_->isNew = true;
  const auto now = Clock::now();
  const std::chrono::duration<double> since = now - state_->shownAt;
  // Before the first one nobody knows whether something moves, so it could.
  state_->shownLately = state_->shownAt == Clock::time_point{}
                            ? state_->quality.leastPerSecond / std::numbers::ln2
                            : state_->shownLately * std::exp2(-since.count()) + 1;
  state_->shownAt = now;
  state_->changed.notify_one();
}

void Sender::hurry(const bool on) {
  const std::scoped_lock lock{state_->mutex};
  state_->inHurry = on;
}

void Sender::sendWhole() {
  const std::scoped_lock lock{state_->mutex};
  state_->wantsWhole = state_->picture.has_value();
  state_->changed.notify_one();
}

std::optional<std::chrono::steady_clock::time_point> Sender::tookAllSince() const {
  const std::scoped_lock lock{state_->mutex};
  const auto& state = *state_;
  const bool isBusy =
      state.isNew || state.isEncodingNew || state.rough > 0 || (state.made && state.made->shown);
  return !state.picture || isBusy ? std::nullopt : std::optional{state.shownAt};
}

std::optional<Sender::Made> Sender::take() {
  const std::scoped_lock lock{state_->mutex};
  return std::exchange(state_->made, std::nullopt);
}

void Sender::setRoom(const double bytesPerSecond, const std::size_t unsent) {
  const std::scoped_lock lock{state_->mutex};
  state_->bytesPerSecond = bytesPerSecond;
  state_->unsent = unsent;
  if (state_->hasRoom()) {
    state_->changed.notify_one();
  }
}

} // namespace video
