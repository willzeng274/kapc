#include "windows.hpp"

#include <input/key_grab.hpp>
#include <input/keys.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace {

constexpr input::Key kLeftWindows = 0x700E3;
constexpr WORD kScanOfWindows = 0x5B;

void press(const bool down, const ULONG_PTR from) {
  INPUT event{};
  event.type = INPUT_KEYBOARD;
  event.ki.wScan = kScanOfWindows;
  event.ki.dwFlags =
      KEYEVENTF_SCANCODE | KEYEVENTF_EXTENDEDKEY | (down ? 0U : DWORD{KEYEVENTF_KEYUP});
  event.ki.dwExtraInfo = from;
  SendInput(1, &event, sizeof(event));
  std::this_thread::sleep_for(std::chrono::milliseconds{50});
}

// The keys that one of them took.
class Taken {
public:
  input::KeyGrab::OnKey add() {
    return [this](const input::Key key, const bool down) {
      const std::scoped_lock lock{mutex_};
      keys_.emplace_back(key, down);
    };
  }
  std::vector<std::pair<input::Key, bool>> take() {
    const std::scoped_lock lock{mutex_};
    return std::exchange(keys_, {});
  }

private:
  std::mutex mutex_;
  std::vector<std::pair<input::Key, bool>> keys_;
};

} // namespace

TEST_CASE("the Windows key goes to the other computer and does nothing here") {
  const std::vector down{std::pair{kLeftWindows, true}};
  const std::vector up{std::pair{kLeftWindows, false}};
  // The newest is asked first, so this one gets what is left for the computer itself.
  Taken here;
  const input::KeyGrab rest{here.add()};
  REQUIRE(rest.works());
  press(true, 0);
  CHECK(here.take() == down);
  {
    Taken there;
    const input::KeyGrab grab{there.add()};
    REQUIRE(grab.works());
    press(false, 0); // It went down here, so it also goes up here.
    CHECK(here.take() == up);
    CHECK(there.take().empty());

    press(true, 0);
    CHECK(there.take() == down);
    press(false, 0);
    CHECK(there.take() == up);
    CHECK(here.take().empty());

    // What someone types here with kapc is for this computer.
    press(true, input::kFromUs);
    press(false, input::kFromUs);
    CHECK(there.take().empty());
  }
  press(true, 0);
  press(false, 0);
  CHECK(here.take().size() == 2);
}

TEST_CASE("keys that Windows tells a hook in its own way are still those keys") {
  struct Told {
    DWORD scan;
    DWORD key;
    bool isExtended;
    input::Key expected;
  };
  for (const auto& [scan, key, isExtended, expected] :
       {Told{0x36, VK_RSHIFT, true, 0x700E5}, Told{0x2A, VK_LSHIFT, false, 0x700E1},
        Told{0x45, VK_NUMLOCK, true, 0x70053}, Told{0x45, VK_PAUSE, false, 0x70048},
        Told{0x5B, VK_LWIN, true, 0x700E3}, Told{0x38, VK_RMENU, true, 0x700E6},
        Told{0x37, VK_SNAPSHOT, true, 0x70046}, Told{0x37, VK_MULTIPLY, false, 0x70055},
        Told{0x1C, VK_RETURN, true, 0x70058}, Told{0x1E, 'A', false, 0x70004}}) {
    CAPTURE(key);
    CHECK(input::toKey(input::codeOfHook(scan, key, isExtended)) == expected);
  }
}
