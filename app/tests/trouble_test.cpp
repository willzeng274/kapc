#include "trouble.hpp"

#include <doctest/doctest.h>

using namespace std::chrono_literals;
using app::Trouble;
using What = app::Trouble::What;

TEST_CASE("someone is told why a screen feels slow, and not about a single late packet") {
  app::TroubleWatch watch;
  net::Time now{1h};
  const auto after = [&](const std::chrono::milliseconds time,
                         const app::TroubleWatch::Signs& signs) {
    Trouble trouble;
    for (const auto end = now + time; now < end; now += 100ms) {
      trouble = watch.look(signs, now);
    }
    return trouble;
  };
  CHECK(after(5s, {.kilobits = 20'000, .late = 30ms}) == Trouble{});
  CHECK(after(500ms, {.kilobits = 20'000, .late = 800ms}) == Trouble{});
  CHECK(after(5s, {.kilobits = 20'000, .late = 30ms}) == Trouble{});

  CHECK(after(1500ms, {.kilobits = 20'000, .late = 812ms}) == Trouble{What::late, 800});
  CHECK(after(1500ms, {.kilobits = 468, .late = 812ms}) == Trouble{What::narrow, 500});
  // It can be read, and then goes away.
  CHECK(after(1s, {.kilobits = 20'000, .late = 30ms}) == Trouble{What::narrow, 500});
  CHECK(after(2s, {.kilobits = 20'000, .late = 30ms}) == Trouble{});

  // Nobody has to wait to learn that nothing comes.
  CHECK(after(100ms, {.quiet = 2s, .kilobits = 20'000, .late = 30ms}) == Trouble{What::silent, 0});
}
