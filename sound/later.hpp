#pragma once

#include <sound/devices.hpp>

#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

namespace sound {

// Opens a device on a thread of its own, however long that takes. open gets a
// version of use that does nothing any more once the result is gone.
template <typename Samples>
[[nodiscard]] Device
later(std::function<void(Samples)> use,
      std::function<std::shared_ptr<void>(std::function<void(Samples)>)> open) {
  struct State {
    std::mutex mutex;
    std::function<void(Samples)> use; // Empty when it is over.
    std::shared_ptr<void> opened;
  };
  const auto state = std::make_shared<State>();
  state->use = std::move(use);
  std::thread{[state, open = std::move(open)] {
    // The device must not own the state that owns it.
    auto opened = open([weak = std::weak_ptr{state}](const Samples samples) {
      if (const auto alive = weak.lock()) {
        const std::scoped_lock lock{alive->mutex};
        if (alive->use) {
          alive->use(samples);
        }
      }
    });
    const std::scoped_lock lock{state->mutex};
    if (state->use) {
      state->opened = std::move(opened);
    }
  }}.detach();
  return Device{state.get(), [state](void*) {
                  // Closing waits for the thread of the device, so not with the lock.
                  std::shared_ptr<void> opened;
                  const std::scoped_lock lock{state->mutex};
                  state->use = nullptr;
                  opened = std::move(state->opened);
                }};
}

} // namespace sound
