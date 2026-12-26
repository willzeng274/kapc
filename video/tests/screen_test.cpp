#include <video/screen.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <future>
#include <thread>

using namespace std::chrono_literals;
using video::Capture;

namespace {

// The first thing that a capture says.
std::optional<video::Picture> first(const std::uint32_t screen) {
  std::promise<std::optional<video::Picture>> promise;
  bool isFirst = true;
  const Capture capture{screen, true, 60, [&](auto picture) {
                          if (isFirst) {
                            isFirst = false;
                            promise.set_value(std::move(picture));
                          }
                        }};
  auto result = promise.get_future();
  REQUIRE(result.wait_for(10s) == std::future_status::ready);
  return result.get();
}

} // namespace

TEST_CASE("a picture shows the whole screen") {
  for (const auto& screen : video::screens()) {
    CAPTURE(screen.name);
    CHECK(screen.pixels.width >= screen.place.width);
    const auto picture = first(screen.id);
    // Some systems ask the user first. Then the capture has to say that it ended.
    if (picture) {
      CHECK(picture->size() == screen.pixels);
      CHECK(!toPixels(*picture).empty());
    } else {
      MESSAGE("this program may not look at the screen");
    }
  }
}

TEST_CASE("a capture of a screen that does not exist ends") {
  CHECK(!first(123456));
}

TEST_CASE("a capture can stop at any time") {
  for (const auto& screen : video::screens()) {
    for (const auto after : {0ms, 5ms, 50ms}) {
      const Capture capture{screen.id, false, 60, [](const auto&) {}};
      std::this_thread::sleep_for(after);
    }
  }
}
