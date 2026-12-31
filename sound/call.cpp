#include <sound/call.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <deque>
#include <map>
#include <mutex>
#include <numbers>
#include <numeric>
#include <thread>

namespace sound {
namespace {

using namespace std::chrono_literals;
using Frame = std::array<float, kSamplesInPacket>;
using Clock = std::chrono::steady_clock;

constexpr auto kFrameTime = 10ms; // The echo filter wants it so.
// More than that is not worth waiting for. The clocks of two devices are never the same.
constexpr std::size_t kMostWaiting = 6 * kSamplesInPacket;
constexpr std::size_t kMostUnsent = 10; // Packets, while the network is busy.
constexpr float kLoudEnough = 0.01F;    // To count as speaking.
constexpr auto kSpeaksFor = 300ms;      // Not only between two words.

// Samples from one thread to another.
class Queue {
public:
  void give(const std::span<const float> samples) {
    const std::scoped_lock lock{mutex_};
    samples_.insert(samples_.end(), samples.begin(), samples.end());
    if (samples_.size() > kMostWaiting) {
      samples_.erase(samples_.begin(),
                     samples_.end() - static_cast<std::ptrdiff_t>(kMostWaiting / 2));
    }
  }
  // Silence if there is not enough yet.
  bool take(const std::span<float> frame) {
    const std::scoped_lock lock{mutex_};
    if (samples_.size() < frame.size()) {
      std::ranges::fill(frame, 0.0F);
      return false;
    }
    const auto end = samples_.begin() + static_cast<std::ptrdiff_t>(frame.size());
    std::copy(samples_.begin(), end, frame.begin());
    samples_.erase(samples_.begin(), end);
    return true;
  }
  void clear() {
    const std::scoped_lock lock{mutex_};
    samples_.clear();
  }

private:
  std::mutex mutex_;
  std::deque<float> samples_;
};

void mixIn(Frame& to, const Frame& from) {
  std::ranges::transform(to, from, to.begin(), std::plus{});
}

// Several who speak at once can be louder than a speaker gets.
void limit(Frame& frame) {
  constexpr float kFree = 0.7F; // Up to there nothing changes.
  for (auto& sample : frame) {
    const float size = std::abs(sample);
    if (size > kFree) {
      const float rest = 1 - kFree;
      sample = std::copysign(kFree + rest * std::tanh((size - kFree) / rest), sample);
    }
  }
}

} // namespace

Device tick(std::function<void()> use) {
  struct Ticker {
    std::atomic<bool> isOver{};
    std::thread thread;
    explicit Ticker(std::function<void()> each)
        : thread{[this, each = std::move(each)] {
            for (auto next = Clock::now(); !isOver; next += kFrameTime) {
              std::this_thread::sleep_until(next);
              each();
            }
          }} {}
    Ticker(const Ticker&) = delete;
    Ticker& operator=(const Ticker&) = delete;
    ~Ticker() {
      isOver = true;
      thread.join();
    }
  };
  return std::make_shared<Ticker>(std::move(use));
}

struct AlsoPlayed::State {
  Queue queue;
  std::atomic<bool> isWanted{};
};

AlsoPlayed::AlsoPlayed() : state_{std::make_unique<State>()} {}
AlsoPlayed::~AlsoPlayed() = default;

void AlsoPlayed::give(const std::span<const float> samples) {
  if (state_->isWanted) {
    state_->queue.give(samples);
  }
}
void AlsoPlayed::want(const bool on) {
  state_->isWanted = on;
  state_->queue.clear();
}
void AlsoPlayed::take(const std::span<float> samples) {
  state_->queue.take(samples);
}

struct Call::State {
  struct Other {
    Player player;
    Encoder encoder;
    Frame said{};
  };

  std::function<void()> wake;
  Devices devices;

  std::mutex mutex; // For all up to the queues.
  std::map<Id, std::unique_ptr<Other>> others;
  std::vector<std::pair<Id, Packet>> packets;
  std::unique_ptr<EchoFilter> filter; // While the microphone is open.
  Clock::time_point playedAt;
  Frame rest{}; // Mixed, but not played yet.
  std::size_t restAt{kSamplesInPacket};

  Queue heard;
  std::atomic<Clock::time_point> spokeAt{Clock::time_point{}};
  std::atomic<float> loudest{};

  Device speaker;
  Device microphone;
  Device clock;

  // The next 10 ms, with the lock.
  Frame mix() {
    Frame all{};
    for (auto& [id, other] : others) {
      other->player.play(other->said);
      mixIn(all, other->said);
    }
    Frame ours{};
    if (filter) {
      Frame played;
      devices.alsoPlayed->take(played);
      mixIn(played, all);
      filter->played(played);
      if (heard.take(ours)) {
        filter->clean(ours);
        const float loud = std::inner_product(ours.begin(), ours.end(), ours.begin(), 0.0F);
        if (loud > kLoudEnough * kLoudEnough * static_cast<float>(ours.size())) {
          spokeAt = Clock::now();
        }
      }
    }
    for (auto& [id, other] : others) {
      Frame next = ours;
      mixIn(next, all);
      std::ranges::transform(next, other->said, next.begin(), std::minus{});
      if (std::ranges::all_of(next, [](const float sample) { return sample == 0; })) {
        continue; // Nobody has to send silence.
      }
      limit(next);
      other->encoder.give(next);
      while (auto packet = other->encoder.take()) {
        packets.emplace_back(id, std::move(*packet));
      }
    }
    if (packets.size() > kMostUnsent * others.size()) {
      packets.erase(packets.begin(),
                    packets.end() - static_cast<std::ptrdiff_t>(kMostUnsent * others.size()));
    }
    limit(all);
    return all;
  }

  void fill(std::span<float> samples) {
    const std::scoped_lock lock{mutex};
    playedAt = Clock::now();
    while (!samples.empty()) {
      if (restAt == rest.size()) {
        rest = mix();
        restAt = 0;
      }
      const auto count = std::min(samples.size(), rest.size() - restAt);
      std::copy_n(rest.begin() + static_cast<std::ptrdiff_t>(restAt), count, samples.begin());
      restAt += count;
      samples = samples.subspan(count);
    }
  }

  // The speaker says when it is time for more. Without one, this does.
  void onTick() {
    constexpr auto kLate = 200ms; // More than any speaker asks for at once.
    {
      const std::scoped_lock lock{mutex};
      if (Clock::now() - playedAt > kLate) {
        static_cast<void>(mix());
      }
      if (packets.empty()) {
        return;
      }
    }
    wake();
  }
};

Call::Call(std::function<void()> wake, Devices devices) : state_{std::make_shared<State>()} {
  state_->wake = std::move(wake);
  state_->devices = std::move(devices);
  auto* const state = state_.get();
  state->clock = state->devices.clock([state] { state->onTick(); });
}

Call::~Call() {
  state_->clock.reset();
  state_->microphone.reset();
  state_->speaker.reset();
}

void Call::add(const Id other) {
  auto next = std::make_unique<State::Other>();
  const std::scoped_lock lock{state_->mutex};
  state_->others.try_emplace(other, std::move(next));
}

void Call::remove(const Id other) {
  const std::scoped_lock lock{state_->mutex};
  state_->others.erase(other);
  std::erase_if(state_->packets, [&](const auto& each) { return each.first == other; });
}

void Call::give(const Id from, const Packet& packet) {
  const std::scoped_lock lock{state_->mutex};
  if (const auto other = state_->others.find(from); other != state_->others.end()) {
    other->second->player.give(packet);
  }
}

std::vector<std::pair<Call::Id, Packet>> Call::take() {
  const std::scoped_lock lock{state_->mutex};
  return std::exchange(state_->packets, {});
}

void Call::listen(const bool on) {
  if (on == (state_->speaker != nullptr)) {
    return;
  }
  setMuted(true);
  state_->speaker.reset(); // Then the clock goes on.
  if (on) {
    auto* const state = state_.get();
    state->speaker =
        state->devices.speaker([state](const std::span<float> samples) { state->fill(samples); });
  }
}

void Call::setMuted(const bool on) {
  if (on == (state_->microphone == nullptr)) {
    return;
  }
  state_->microphone.reset(); // Not with the lock, because it waits for its thread.
  state_->heard.clear();
  state_->devices.alsoPlayed->want(!on);
  {
    const std::scoped_lock lock{state_->mutex};
    state_->filter = on ? nullptr : std::make_unique<EchoFilter>();
  }
  state_->spokeAt = Clock::time_point{};
  if (!on) {
    auto* const state = state_.get();
    state->microphone = state->devices.microphone([state](const std::span<const float> samples) {
      state->heard.give(samples);
      float loud = state->loudest;
      for (const float sample : samples) {
        loud = std::max(loud, std::abs(sample));
      }
      state->loudest = loud;
    });
  }
}

bool Call::isSpeaking() const {
  return Clock::now() - state_->spokeAt.load() < kSpeaksFor;
}

float Call::loudest() {
  return state_->loudest.exchange(0);
}

Device ring(const std::function<Device(Fill)>& speaker) {
  static constexpr std::array kNotes{659.3, 880.0}; // In Hz, one after the other.
  constexpr double kNote = 0.35;                    // In seconds.
  constexpr double kAgainAfter = 2.4;               // Mostly a pause.
  constexpr double kLoud = 0.14;                    // Of 1, which hurts with headphones.
  return speaker([at = std::size_t{}](const std::span<float> samples) mutable {
    for (std::size_t place = 0; place + 1 < samples.size(); place += kChannels, ++at) {
      const double time = std::fmod(static_cast<double>(at) / kRate, kAgainAfter);
      double sum = 0;
      for (std::size_t note = 0; note < kNotes.size(); ++note) {
        const double since = time - static_cast<double>(note) * kNote / 2;
        if (since >= 0 && since < 2 * kNote) {
          const double begins = std::min(since * 200, 1.0); // Or it would click.
          sum += begins * std::exp(-since * 7) *
                 std::sin(2 * std::numbers::pi * kNotes.at(note) * since);
        }
      }
      samples[place] = samples[place + 1] = static_cast<float>(kLoud * sum);
    }
  });
}

} // namespace sound
