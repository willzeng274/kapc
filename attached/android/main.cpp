// Android phones and tablets for kapc, by cable or Wi-Fi. What it is told and says is in
// attached/helper.hpp. The screen and the touches go through the server of scrcpy, which this
// copies to the phone for as long as someone uses it, and which needs nothing to be installed.

#include "adb.hpp"
#include "control.hpp"

#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <csignal>
#include <iostream>
#include <map>
#include <mutex>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace std::chrono_literals;

constexpr std::string_view kVersion = SCRCPY_VERSION; // The server only starts for its own one.
constexpr std::string_view kPlace = "/data/local/tmp/kapc-server.jar";
constexpr auto kLookEvery = 1s;        // Someone plugs it in and then looks for it on the screen.
constexpr auto kStartAgainAfter = 10s; // Google's tools may be installed later.
// For the server to start, which takes a second or two on an old phone.
constexpr auto kPatience = 10s;
constexpr auto kTryEvery = 50ms;

struct About {
  std::string id; // The same by cable and on Wi-Fi.
  std::string name;
  std::string version;
  int width{};
  int height{};
  int density{};
};

std::string trimmed(std::string text) {
  std::erase_if(text, [](const char each) { return each == '\r' || each == '\t'; });
  text.erase(text.find_last_not_of(" \n") + 1);
  return text;
}

// From the front of a text, or 0.
int takeNumber(std::string_view& text) {
  int number{};
  const auto [rest, error] = std::from_chars(text.data(), text.data() + text.size(), number);
  text.remove_prefix(static_cast<std::size_t>(rest - text.data()));
  return error == std::errc{} ? number : 0;
}

std::optional<About> ask(const std::string& serial) {
  // Each on a line of its own. The last of those with a size is what the owner chose.
  std::istringstream answer{trimmed(adb::run(
      serial, "getprop ro.serialno; settings get global device_name; getprop ro.product.model; "
              "getprop ro.build.version.release; wm size | tail -n 1 | sed 's/.*: //'; "
              "wm density | tail -n 1 | sed 's/.*: //'"))};
  About about;
  std::string model;
  std::string size;
  std::string density;
  for (auto* const each : {&about.id, &about.name, &model, &about.version, &size, &density}) {
    std::getline(answer, *each);
  }
  if (about.name.empty() || about.name == "null") {
    about.name = model;
  }
  // It names a folder too.
  std::erase_if(about.id, [](const char each) {
    return std::isalnum(static_cast<unsigned char>(each)) == 0 && each != '-';
  });
  std::string_view pixels{size}; // Such as 1080x2400.
  about.width = takeNumber(pixels);
  pixels.remove_prefix(std::min<std::size_t>(pixels.size(), 1));
  about.height = takeNumber(pixels);
  std::string_view dots{density};
  about.density = takeNumber(dots);
  if (about.id.empty() || about.width <= 0 || about.height <= 0 || about.density <= 0) {
    return std::nullopt;
  }
  return about;
}

// Pixels for one unit of its apps.
int scaleOf(const About& about) {
  constexpr int kUsual = 160; // Android calls this 1.
  return std::max((about.density + kUsual / 2) / kUsual, 1);
}

void watch() {
  std::map<std::string, About> known; // By what the bridge calls them.
  std::optional<std::string> told;
  std::chrono::steady_clock::time_point startedAt{};
  for (;; std::this_thread::sleep_for(kLookEvery)) {
    std::map<std::string, std::string> lines; // By identifier, so that each is there once.
    try {
      for (const auto& phone : adb::phones()) {
        if (!known.contains(phone.serial)) {
          if (auto about = ask(phone.serial)) {
            known.emplace(phone.serial, std::move(*about));
          }
        }
        const auto found = known.find(phone.serial);
        if (found == known.end() || (phone.isWireless && lines.contains(found->second.id))) {
          continue; // The cable is faster.
        }
        const auto& about = found->second;
        std::ostringstream line;
        line << about.id << '\t' << (phone.isWireless ? "wifi" : "cable") << '\t' << about.width
             << '\t' << about.height << '\t' << scaleOf(about) << "\tAndroid " << about.version
             << '\t' << about.name << '\n';
        lines[about.id] = line.str();
      }
    } catch (const adb::Problem&) {
      if (const auto now = std::chrono::steady_clock::now(); now > startedAt + kStartAgainAfter) {
        startedAt = now;
        adb::start();
      }
    }
    std::string list;
    for (const auto& [id, line] : lines) {
      list += line;
    }
    if (told != list) {
      std::cout << list << '\n' << std::flush;
      told = std::move(list);
    }
  }
}

std::string find(const std::string& id) {
  std::optional<std::string> wireless;
  for (const auto& phone : adb::phones()) {
    if (const auto about = ask(phone.serial); about && about->id == id) {
      if (!phone.isWireless) {
        return phone.serial;
      }
      wireless = phone.serial;
    }
  }
  if (!wireless) {
    throw adb::Problem{"it is not connected"};
  }
  return *wireless;
}

std::uint64_t number(const std::span<const std::byte> bytes) {
  std::uint64_t result{};
  for (const auto each : bytes) {
    result = result << 8 | std::to_integer<std::uint64_t>(each);
  }
  return result;
}

// One that was asked for, and its codec.
class Server {
public:
  Server(const std::string& serial, const std::filesystem::path& file) {
    adb::copy(serial, file, kPlace);
    constexpr unsigned kMost = 0x7FFFFFFF; // It reads it as a number with a sign.
    std::ostringstream name;
    name << std::hex << (std::random_device{}() & kMost);
    auto label = name.str();
    label.insert(0, 8 - label.size(), '0');
    const auto codec = canDo(serial, "video/hevc") ? "h265" : "h264";
    isHevc_ = codec == std::string_view{"h265"};
    std::ostringstream command;
    command << "shell:CLASSPATH=" << kPlace << " app_process / com.genymobile.scrcpy.Server "
            << kVersion << " scid=" << label << " log_level=warn tunnel_forward=true audio=false"
            << " video_codec=" << codec << " send_device_meta=false clipboard_autosync=false"
            << " stay_awake=true capture_orientation=@0 max_fps=60";
    log_.emplace(adb::connect(serial, command.str()));
    const auto socket = "localabstract:scrcpy_" + label;
    for (const auto end = std::chrono::steady_clock::now() + kPatience;;) {
      try {
        auto stream = adb::connect(serial, socket);
        static_cast<void>(stream.readText(1)); // It is there.
        video_.emplace(std::move(stream));
        break;
      } catch (const adb::Problem&) {
        if (std::chrono::steady_clock::now() > end) {
          log_->end();
          throw adb::Problem{"the phone does not show its screen: " + log_->readAll()};
        }
        std::this_thread::sleep_for(kTryEvery);
      }
    }
    control_.emplace(adb::connect(serial, socket));
  }

  [[nodiscard]] adb::Stream& video() { return *video_; }
  [[nodiscard]] adb::Stream& control() { return *control_; }
  [[nodiscard]] bool isHevc() const { return isHevc_; }
  void end() const {
    video_->end();
    control_->end();
  }

private:
  static bool canDo(const std::string& serial, const std::string_view kind) {
    const auto all = adb::run(serial, "dumpsys media.player");
    const auto encoders = all.find("Encoder infos");
    return encoders != std::string::npos && all.find(kind, encoders) != std::string::npos;
  }
  bool isHevc_{};
  std::optional<adb::Stream> log_; // The server ends with it.
  std::optional<adb::Stream> video_;
  std::optional<adb::Stream> control_;
};

void use(const std::string& id, const std::filesystem::path& file) {
  const auto serial = find(id);
  const auto about = ask(serial);
  Server server{serial, file};
  std::mutex mutex; // For control, which both threads below need.
  android::Control control;
  control.setDensity(about ? scaleOf(*about) : 1);
  std::atomic<bool> shows{};
  const auto send = [&](const android::Bytes& bytes) {
    if (!bytes.empty()) {
      server.control().write(bytes);
    }
  };
  send(android::Control::plugInKeyboard());

  std::thread{[&] { // It tells about its clipboard and such, and would wait if nobody listened.
    static_cast<void>(server.control().readAll());
  }}
      .detach();
  std::thread{[&] {
    try {
      for (std::string line; std::getline(std::cin, line);) {
        const std::scoped_lock lock{mutex};
        if (line == "show on" || line == "show off") {
          shows = line == "show on";
        } else {
          send(control.read(line));
        }
      }
      const std::scoped_lock lock{mutex};
      send(control.letGo());
    } catch (const adb::Problem& problem) {
      std::cerr << problem.what() << '\n';
    }
    server.end();
    std::_Exit(0); // Without waiting for the phone.
  }}.detach();

  constexpr std::uint64_t kSession = 1ULL << 63; // See Streamer.java of scrcpy.
  constexpr std::uint64_t kSetup = 1ULL << 62;   // The same.
  constexpr std::uint64_t kWhole = 1ULL << 61;   // The same.
  constexpr std::size_t kHead = 12;              // The flags and a length.
  auto& video = server.video();
  static_cast<void>(video.readText(4)); // The codec, which we chose.
  std::vector<std::byte> setup;
  while (true) {
    std::array<std::byte, kHead> head{};
    video.read(head);
    const auto flags = number(std::span{head}.first<8>());
    if ((flags & kSession) != 0) {
      const std::scoped_lock lock{mutex};
      control.resize({.width = static_cast<std::uint16_t>(number(std::span{head}.subspan<4, 4>())),
                      .height = static_cast<std::uint16_t>(number(std::span{head}.last<4>()))});
      continue;
    }
    std::vector<std::byte> picture(number(std::span{head}.last<4>()));
    video.read(picture);
    if ((flags & kSetup) != 0) {
      setup = std::move(picture);
      continue;
    }
    const bool isWhole = (flags & kWhole) != 0;
    if (isWhole) { // So that it can be understood without the one before.
      picture.insert(picture.begin(), setup.begin(), setup.end());
    }
    if (!shows) {
      continue;
    }
    std::array<char, 5> front{};
    for (std::size_t at = 0; at < 4; ++at) {
      front[at] = static_cast<char>(picture.size() >> 8 * at);
    }
    front[4] = static_cast<char>((isWhole ? 1 : 0) | (server.isHevc() ? 0 : 2));
    std::cout.write(front.data(), front.size());
    std::cout.write(reinterpret_cast<const char*>(picture.data()),
                    static_cast<std::streamsize>(picture.size()));
    std::cout.flush();
  }
}

} // namespace

int main(const int count, const char* const* const words) {
  const std::vector<std::string> all(words, words + count);
  std::signal(SIGPIPE, SIG_IGN); // Writing to a phone that is gone fails instead.
  try {
    if (all.size() >= 2 && all[1] == "watch") {
      std::thread{[] {
        for (std::string line; std::getline(std::cin, line);) { // It has no use for them.
        }
        std::_Exit(0);
      }}.detach();
      watch();
    } else if (all.size() >= 3 && all[1] == "use") {
      const auto folder = std::filesystem::path{all[0]}.parent_path();
      const auto inApp = folder.parent_path() / "Resources/scrcpy-server"; // On macOS.
      use(all[2], std::filesystem::exists(inApp) ? inApp : folder / "scrcpy-server");
    } else {
      std::cerr << "kapc-android watch FOLDER, or kapc-android use ID FOLDER\n";
      return 2;
    }
  } catch (const std::exception& problem) {
    std::cerr << problem.what() << '\n';
    return 1;
  }
}
