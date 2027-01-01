#include <attached/devices.hpp>
#include <input/injector.hpp>
#include <video/codec.hpp>

#include <doctest/doctest.h>

#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

bool waitFor(const std::function<bool()>& isSo) {
  const auto end = std::chrono::steady_clock::now() + 10s;
  while (!isSo()) {
    if (std::chrono::steady_clock::now() > end) {
      return false;
    }
    std::this_thread::sleep_for(5ms);
  }
  return true;
}

// A folder with the pretended phone in it.
struct Phone {
  fs::path before{fs::current_path()};
  fs::path folder{fs::temp_directory_path() / ("attached" + std::to_string(getpid()))};
  attached::Devices devices{{FAKE}};

  Phone() {
    fs::remove_all(folder);
    fs::create_directories(folder);
    fs::current_path(folder);
    std::ofstream{"picture"};
    devices.look(true);
    REQUIRE(waitFor([&] { return !devices.list().empty(); }));
  }
  ~Phone() {
    fs::current_path(before);
    fs::remove_all(folder);
  }
  Phone(const Phone&) = delete;
  Phone& operator=(const Phone&) = delete;

  [[nodiscard]] std::vector<std::string> log() const {
    std::ifstream file{folder / "log"};
    std::vector<std::string> lines;
    for (std::string line; std::getline(file, line);) {
      lines.push_back(line);
    }
    return lines;
  }
};

} // namespace

TEST_CASE("a phone is found while someone looks for it") {
  Phone phone;
  const auto all = phone.devices.list();
  REQUIRE(all.size() == 1);
  CHECK(all[0].name == "A phone");
  CHECK(all[0].system == "iOS 27");
  CHECK(all[0].screen.pixels == video::Size{320, 640});
  CHECK(all[0].screen.place == video::Size{160, 320});
  phone.devices.look(false);
  CHECK(phone.devices.list().empty());
  CHECK_FALSE(phone.devices.injector(all[0].id));
}

TEST_CASE("a phone is looked for at other addresses, and each is only told once") {
  Phone phone;
  phone.devices.lookAt({"100.64.0.2", "fd7a::2"});
  for (int times = 0; times < 3; ++times) {
    phone.devices.look(true);
  }
  CHECK(waitFor([&] { return !phone.log().empty(); }));
  phone.devices.lookAt({});
  phone.devices.look(true);
  CHECK(waitFor([&] { return phone.log().size() == 2; }));
  CHECK(phone.log() == std::vector<std::string>{"places 100.64.0.2 fd7a::2", "places"});
}

TEST_CASE("the mouse and the keyboard go to the phone") {
  Phone phone;
  {
    auto hands = phone.devices.injector("one");
    REQUIRE(hands);
    hands->move(40, 240);
    CHECK(phone.devices.pointer("one") == std::pair{40.0, 240.0});
    hands->button(input::Button::left, true, 1);
    hands->button(input::Button::left, false, 1);
    hands->scroll(0, input::kScrollStep, false);
    hands->key(0x70004, true);
    hands->key(0x700E3, true);
    hands->key(0x7000B, true); // Goes home, and the phone hears no H.
    hands->key(0x7000B, false);
    hands->key(0x700E3, false);
    hands->write("a\\b");
    // One that leaves lets go.
  }
  const std::vector<std::string> expected{"use one",
                                          "move 0.250000 0.750000",
                                          "press down",
                                          "press up",
                                          "scroll 0.000000 0.125000",
                                          "key 4 down",
                                          "key 227 down",
                                          "home",
                                          "key 227 up",
                                          "write a\\\\b",
                                          "key 4 up",
                                          "left"};
  waitFor([&] { return phone.log().size() >= expected.size(); });
  CHECK(phone.log() == expected);
}

TEST_CASE("whoever uses it hears when it is gone, and can use it again") {
  Phone phone;
  const std::string screen = "one";
  auto hands = phone.devices.injector(screen);
  REQUIRE(hands);
  std::atomic<int> ended{};
  const auto shown = phone.devices.show(screen, [&](const auto& picture) { ended += !picture; });
  CHECK(hands->isAllowed());
  hands->write("end");
  CHECK(waitFor([&] { return ended == 1 && !hands->isAllowed(); }));
  hands = phone.devices.injector(screen);
  REQUIRE(hands);
  CHECK(hands->isAllowed());
}

TEST_CASE("several can look at one phone") {
  constexpr video::Size kSize{160, 320};
  auto encoder = video::Encoder::make(video::Codec::hevc, kSize, {});
  if (!encoder) {
    MESSAGE("this computer cannot make H.265");
    return;
  }
  Phone phone;
  const std::vector<std::uint32_t> blue(std::size_t{160} * 320, 0xFF2040C0);
  const auto frame = encoder->encode(video::fromPixels(blue, kSize), 1e6, true);
  REQUIRE(frame);
  {
    std::ofstream file{"picture", std::ios::binary};
    const auto length = static_cast<std::uint32_t>(frame->bytes.size());
    for (int shift = 0; shift < 32; shift += 8) {
      file.put(static_cast<char>(length >> shift));
    }
    file.put(1);
    file.write(reinterpret_cast<const char*>(frame->bytes.data()),
               static_cast<std::streamsize>(length));
  }
  const std::string screen = "one";
  std::atomic<int> first{};
  std::atomic<int> second{};
  auto one = phone.devices.show(screen, [&](const auto& picture) { first += picture.has_value(); });
  CHECK(waitFor([&] { return first > 0; }));
  const auto two =
      phone.devices.show(screen, [&](const auto& picture) { second += picture.has_value(); });
  one.reset();
  CHECK(waitFor([&] { return second > 0; }));
  CHECK(phone.log().front() == "use one");
  CHECK(std::ranges::count(phone.log(), "use one") == 1);
  CHECK(std::ranges::count(phone.log(), "show off") == 0);
}
