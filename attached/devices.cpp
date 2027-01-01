#include <attached/devices.hpp>

#include "helper.hpp"
#include "output.hpp"

#include <input/native.hpp>
#include <journal/journal.hpp>
#include <video/receiver.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <map>
#include <mutex>
#include <string>
#include <utility>

namespace attached {
namespace {

using namespace std::chrono_literals;

// A helper that ended is started again, but not all the time if it cannot work.
constexpr auto kStartAgainAfter = 10s;

// It has only one.
video::Screen screenOf(const Found& found) {
  return {.id = 1,
          .name = found.name,
          .pixels = found.pixels,
          .place = {found.pixels.width / found.scale, found.pixels.height / found.scale}};
}

// Always with a point, whatever the language of the system.
std::string text(const double number) {
  constexpr int kDigits = 6;   // Finer than any screen.
  std::array<char, 32> room{}; // More than these numbers can have.
  const auto [end, error] = std::to_chars(room.data(), room.data() + room.size(), number,
                                          std::chars_format::fixed, kDigits);
  return error == std::errc{} ? std::string{room.data(), end} : "0";
}

std::string text(const double first, const double second) {
  return text(first) + " " + text(second);
}

// The video of a device is a little larger than its screen, by less than the largest block of
// H.265.
video::Picture withoutEdge(const video::Picture& picture, const video::Size screen) {
  constexpr int kBlock = 64; // Pixels.
  const auto size = picture.size();
  const bool isEdge = size.width - screen.width < kBlock && size.height - screen.height < kBlock;
  return isEdge ? video::cut(picture, screen) : picture;
}

// One device while anyone sees or uses it.
class InUse {
public:
  InUse(const std::filesystem::path& program, const std::string& id,
        const std::filesystem::path& folder, const video::Size screen)
      : screen_{screen}, helper_{startHelper(program, {"use", id, folder.string()},
                                             [this](const auto& part) { read(part); })} {}

  [[nodiscard]] bool isRunning() const { return helper_ && helper_->isRunning(); }
  void tell(const std::string& line) const {
    if (helper_) {
      helper_->tell(line);
    }
  }

  void pointsAt(const std::pair<double, double>& place) {
    const std::scoped_lock lock{mutex_};
    pointer_ = place;
  }
  [[nodiscard]] std::pair<double, double> pointer() const {
    const std::scoped_lock lock{mutex_};
    return pointer_;
  }

  int show(video::Capture::OnPicture onPicture) {
    const std::scoped_lock lock{mutex_};
    const int number = next_++;
    viewers_.emplace(number, std::make_unique<Viewer>(std::move(onPicture), *this));
    tell("show on");
    tell("whole");
    return number;
  }
  void leave(const int number) {
    std::unique_ptr<Viewer> gone; // Waits for its picture, which may need the others.
    const std::scoped_lock lock{mutex_};
    gone = std::move(viewers_.at(number));
    viewers_.erase(number);
    if (viewers_.empty()) {
      tell("show off");
    }
  }

private:
  struct Viewer {
    Viewer(video::Capture::OnPicture to, const InUse& from)
        : onPicture{std::move(to)}, receiver{[this, &from](video::Receiver::Decoded decoded) {
            if (decoded.picture) {
              // A phone sends the same one again and again while nothing moves.
              if (!last || !video::isSame(*last, *decoded.picture)) {
                last = decoded.picture;
                onPicture(withoutEdge(*decoded.picture, from.screen_));
              }
            } else if (decoded.wantsWhole) {
              from.tell("whole");
            }
          }} {}
    video::Capture::OnPicture onPicture;
    std::optional<video::Picture> last;
    video::Receiver receiver;
  };

  void read(const std::vector<std::byte>& part) {
    const std::scoped_lock lock{mutex_};
    const bool goesOn = !part.empty() && reader_.read(part, [this](const video::Frame& frame) {
      for (const auto& [number, viewer] : viewers_) {
        viewer->receiver.give(frame);
      }
    });
    if (!goesOn) {
      for (const auto& [number, viewer] : viewers_) {
        viewer->onPicture(std::nullopt);
      }
    }
  }

  const video::Size screen_;
  mutable std::mutex mutex_;
  std::pair<double, double> pointer_;
  PictureReader reader_;
  std::map<int, std::unique_ptr<Viewer>> viewers_;
  int next_{};
  std::unique_ptr<Helper> helper_; // Last, because it uses the others.
};

class Look {
public:
  Look(std::shared_ptr<InUse> device, video::Capture::OnPicture onPicture)
      : device_{std::move(device)}, number_{device_->show(std::move(onPicture))} {}
  ~Look() { device_->leave(number_); }
  Look(const Look&) = delete;
  Look& operator=(const Look&) = delete;

private:
  std::shared_ptr<InUse> device_;
  int number_;
};

// The mouse is a finger, and the keyboard is one that is plugged in.
class Hands final : public input::Injector::Native {
public:
  Hands(std::shared_ptr<InUse> device, video::Screen screen)
      : device_{std::move(device)}, screen_{std::move(screen)} {}

  void move(const double x, const double y, const std::set<input::Button>&) override {
    device_->pointsAt({x, y});
    device_->tell("move " + text(x / screen_.place.width, y / screen_.place.height));
  }
  void moveBy(int, int, const std::set<input::Button>&) override {} // Nothing holds a finger.
  void button(const input::Button button, const bool down, int) override {
    using input::Button;
    if (button == Button::left || button == Button::right) { // One of them stays down longer.
      device_->tell(down ? "press down" : "press up");
    } else if (button == Button::middle && down) {
      device_->tell("home");
    }
  }
  void scroll(const int right, const int down, bool) override {
    constexpr double kPart = double{input::kPixelsInStep} / input::kScrollStep;
    device_->tell("scroll " +
                  text(right * kPart / screen_.place.width, down * kPart / screen_.place.height));
  }
  void key(int, const input::Key key, const bool down, const bool repeats) override {
    constexpr input::Key kPage = 0x10000;
    constexpr input::Key kKeyboard = 0x07;
    // As in iPhone Mirroring. The phone does not do it for a keyboard of this kind.
    constexpr input::Key kH = 0x7000B;
    constexpr input::Key kTab = 0x7002B;
    constexpr input::Key kLeftCommand = 0x700E3;
    constexpr input::Key kRightCommand = 0x700E7;
    if (key == kLeftCommand || key == kRightCommand) {
      withCommand_ = down;
    }
    if (withCommand_ && (key == kH || key == kTab)) {
      if (down && !repeats) {
        device_->tell(key == kH ? "home" : "apps");
      }
      return;
    }
    if (!repeats && key / kPage == kKeyboard) { // It repeats by itself.
      device_->tell("key " + std::to_string(key % kPage) + (down ? " down" : " up"));
    }
  }
  void write(const std::string& letters) override { device_->tell("write " + escaped(letters)); }
  void pinch(input::Phase, const double larger) override { device_->tell("pinch " + text(larger)); }
  void swipe(const input::SwipeMove& move) override {
    const auto swipe = swipes_.read(move);
    if (swipe == input::Swipe::up) {
      device_->tell("apps");
    } else if (swipe == input::Swipe::down) {
      device_->tell("home");
    }
  }
  [[nodiscard]] bool isAllowed() const override { return device_->isRunning(); }

private:
  bool withCommand_{};
  input::SwipeReader swipes_;
  std::shared_ptr<InUse> device_;
  video::Screen screen_;
};

} // namespace

struct Devices::State {
  struct Kind {
    std::filesystem::path program;
    std::vector<Found> found;
    ListReader reader;
    std::chrono::steady_clock::time_point startedAt{};
    std::unique_ptr<Helper> watch;
    std::vector<std::string> told; // Places.
  };
  mutable std::mutex mutex;
  std::vector<std::unique_ptr<Kind>> kinds;
  std::filesystem::path folder;
  std::vector<std::string> places;
  std::map<std::string, std::weak_ptr<InUse>> inUse;
  std::map<std::string, input::Injector::Seat> seats;

  void watch(Kind& kind) {
    const auto now = std::chrono::steady_clock::now();
    if (kind.watch && kind.watch->isRunning()) {
      return tellPlaces(kind);
    }
    if (now < kind.startedAt + kStartAgainAfter) {
      return;
    }
    kind.startedAt = now;
    kind.reader = {};
    kind.told.clear();
    kind.watch =
        startHelper(kind.program, {"watch", folder.string()}, [this, &kind](const auto& part) {
          const std::scoped_lock lock{mutex};
          auto list = part.empty() ? std::vector<Found>{} : kind.reader.read(part);
          if (list && *list != kind.found) {
            kind.found = std::move(*list);
            for (const auto& each : kind.found) {
              journal::write("attached", {{"system", each.system},
                                          {"by_cable", each.byCable},
                                          {"elsewhere", each.isElsewhere}});
            }
          }
        });
  }

  void tellPlaces(Kind& kind) const {
    if (kind.told != places) {
      kind.told = places;
      std::string line{"places"};
      for (const auto& place : places) {
        line += " " + place;
      }
      kind.watch->tell(line);
    }
  }

  struct Opened {
    std::shared_ptr<InUse> use;
    video::Screen screen;
  };
  [[nodiscard]] std::optional<Opened> open(const std::string& id) {
    for (const auto& kind : kinds) {
      const auto found = std::ranges::find(kind->found, id, &Found::id);
      if (found == kind->found.end()) {
        continue;
      }
      auto& last = inUse[id];
      auto use = last.lock();
      if (!use || !use->isRunning()) {
        last = use = std::make_shared<InUse>(kind->program, id, folder, found->pixels);
      }
      return Opened{.use = std::move(use), .screen = screenOf(*found)};
    }
    return std::nullopt;
  }
};

Devices::Devices() : Devices{helpers()} {}
Devices::Devices(std::vector<std::filesystem::path> helpers) : state_{std::make_unique<State>()} {
  for (auto& program : helpers) {
    state_->kinds.push_back(std::make_unique<State::Kind>());
    state_->kinds.back()->program = std::move(program);
  }
}
Devices::~Devices() {
  look(false);
}

void Devices::lookAt(std::vector<std::string> addresses) {
  state_->places = std::move(addresses);
}

void Devices::look(const bool on, const std::filesystem::path& folder) {
  {
    const std::scoped_lock lock{state_->mutex};
    state_->folder = folder;
  }
  for (const auto& kind : state_->kinds) {
    if (on) {
      state_->watch(*kind);
      continue;
    }
    kind->watch.reset(); // Before the lock, which it may be waiting for.
    const std::scoped_lock lock{state_->mutex};
    kind->found.clear();
    kind->startedAt = {};
  }
}

std::vector<Device> Devices::list() const {
  const std::scoped_lock lock{state_->mutex};
  std::vector<Device> all;
  for (const auto& kind : state_->kinds) {
    for (const auto& each : kind->found) {
      all.push_back({.id = each.id,
                     .name = each.name,
                     .system = each.system,
                     .byCable = each.byCable,
                     .screen = screenOf(each)});
    }
  }
  return all;
}

std::shared_ptr<void> Devices::show(const std::string& id, video::Capture::OnPicture onPicture) {
  const std::scoped_lock lock{state_->mutex};
  const auto opened = state_->open(id);
  return opened ? std::make_shared<Look>(opened->use, std::move(onPicture)) : nullptr;
}

std::optional<input::Injector> Devices::injector(const std::string& id) {
  const std::scoped_lock lock{state_->mutex};
  auto opened = state_->open(id);
  if (!opened) {
    return std::nullopt;
  }
  return state_->seats[id].join(
      [&] { return std::make_unique<Hands>(std::move(opened->use), std::move(opened->screen)); });
}

std::pair<double, double> Devices::pointer(const std::string& id) const {
  const std::scoped_lock lock{state_->mutex};
  const auto found = state_->inUse.find(id);
  const auto use = found == state_->inUse.end() ? nullptr : found->second.lock();
  return use ? use->pointer() : std::pair<double, double>{};
}

} // namespace attached
