#include <video/receiver.hpp>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>

namespace video {

struct Receiver::State {
  explicit State(OnFrame callback) : onFrame{std::move(callback)} {}

  const OnFrame onFrame;

  std::mutex mutex;
  std::condition_variable changed;
  bool stopping{};
  std::deque<Frame> frames;
  std::thread thread;

  void run() {
    std::optional<Decoder> decoder;
    Codec codec{};
    bool lost = false;
    std::unique_lock lock{mutex};
    for (;;) {
      changed.wait(lock, [&] { return stopping || !frames.empty(); });
      if (stopping) {
        return;
      }
      const auto frame = std::move(frames.front());
      frames.pop_front();
      lock.unlock();
      if (lost && !frame.whole) {
        onFrame({});
        lock.lock();
        continue;
      }
      if (!decoder || codec != frame.codec) {
        codec = frame.codec;
        decoder.emplace(codec);
      }
      const auto start = std::chrono::steady_clock::now();
      auto picture = decoder->decode(frame.bytes);
      const auto took = std::chrono::steady_clock::now() - start;
      lost = !picture;
      onFrame({.picture = std::move(picture),
               .wantsWhole = lost,
               .took = std::chrono::duration_cast<std::chrono::microseconds>(took),
               .inHardware = decoder->isInHardware()});
      lock.lock();
    }
  }
};

Receiver::Receiver(OnFrame onFrame) : state_{std::make_unique<State>(std::move(onFrame))} {
  state_->thread = std::thread{[&state = *state_] { state.run(); }};
}
Receiver::~Receiver() {
  if (state_) {
    {
      const std::scoped_lock lock{state_->mutex};
      state_->stopping = true;
    }
    state_->changed.notify_one();
    state_->thread.join();
  }
}
Receiver::Receiver(Receiver&&) noexcept = default;
Receiver& Receiver::operator=(Receiver&&) noexcept = default;

void Receiver::give(Frame frame) {
  const std::scoped_lock lock{state_->mutex};
  state_->frames.push_back(std::move(frame));
  state_->changed.notify_one();
}

} // namespace video
