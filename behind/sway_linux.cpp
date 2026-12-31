#include "sway_linux.hpp"

#include <elements/elements.hpp>

#include <nlohmann/json.hpp>
#include <screencopy.h>
#include <virtual_keyboard.h>
#include <virtual_pointer.h>
#include <wayland-client.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <climits>
#include <cstring>
#include <map>
#include <span>
#include <thread>
#include <utility>

#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace behind {
namespace {

using namespace std::chrono_literals;
using elements::Problem;
using nlohmann::json;

// For each press and each release. xdotool types as fast.
constexpr auto kKey = 12ms;
// Programs read a new keyboard layout at their own pace.
constexpr auto kLayout = 40ms;

class File {
public:
  explicit File(const int number = -1) : number_{number} {}
  ~File() {
    if (number_ >= 0) {
      close(number_);
    }
  }
  File(const File&) = delete;
  File& operator=(const File&) = delete;
  [[nodiscard]] int get() const { return number_; }

private:
  int number_;
};

// Memory that the desktop can read and write too.
class Shared {
public:
  explicit Shared(const std::size_t size) : file_{memfd_create("kapc", MFD_CLOEXEC)}, size_{size} {
    if (file_.get() < 0 || ftruncate(file_.get(), static_cast<off_t>(size)) != 0) {
      throw Problem{"there is not enough memory"};
    }
    memory_ = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, file_.get(), 0);
    if (memory_ == MAP_FAILED) {
      throw Problem{"there is not enough memory"};
    }
  }
  ~Shared() { munmap(memory_, size_); }
  Shared(const Shared&) = delete;
  Shared& operator=(const Shared&) = delete;
  [[nodiscard]] int file() const { return file_.get(); }
  [[nodiscard]] std::byte* data() const { return static_cast<std::byte*>(memory_); }
  [[nodiscard]] std::size_t size() const { return size_; }

private:
  File file_;
  std::size_t size_;
  void* memory_{};
};

// One question and its answer, as `man sway-ipc` has it.
enum class Ask : std::uint32_t { run = 0, outputs = 3, tree = 4, seats = 101 };

json ask(const std::string& socketPath, const Ask what, const std::string& text = {}) {
  constexpr std::string_view kMagic = "i3-ipc";
  const File file{socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0)};
  sockaddr_un address{.sun_family = AF_UNIX, .sun_path = {}};
  if (socketPath.size() >= sizeof(address.sun_path)) {
    throw Problem{"Sway has an address that is too long"};
  }
  std::ranges::copy(socketPath, address.sun_path);
  if (connect(file.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
    throw Problem{"Sway does not answer"};
  }
  const std::array<std::uint32_t, 2> head{static_cast<std::uint32_t>(text.size()),
                                          static_cast<std::uint32_t>(what)};
  std::string message{kMagic};
  message.append(reinterpret_cast<const char*>(head.data()), sizeof(head));
  message += text;
  if (send(file.get(), message.data(), message.size(), MSG_NOSIGNAL) !=
      static_cast<ssize_t>(message.size())) {
    throw Problem{"Sway does not answer"};
  }
  const auto receive = [&](char* const to, const std::size_t size) {
    for (std::size_t at = 0; at < size;) {
      const auto got = recv(file.get(), to + at, size - at, 0);
      if (got <= 0) {
        throw Problem{"Sway does not answer"};
      }
      at += static_cast<std::size_t>(got);
    }
  };
  std::string start(message.size() - text.size(), '\0');
  receive(start.data(), start.size());
  std::uint32_t size{};
  std::memcpy(&size, start.data() + kMagic.size(), sizeof(size));
  std::string answer(size, '\0');
  receive(answer.data(), answer.size());
  return json::parse(answer, nullptr, false);
}

Sway::Window toWindow(const json& node) {
  const auto& place = node.at("rect");
  return {.id = node.at("id"),
          .title = node["name"].is_string() ? node["name"].get<std::string>() : std::string{},
          .left = place.at("x"),
          .top = place.at("y"),
          .width = place.at("width"),
          .height = place.at("height"),
          .isVisible = node.value("visible", false)};
}

void addWindows(const json& node, const std::uint32_t process, std::vector<Sway::Window>& to) {
  if (node.value("pid", 0U) == process) {
    to.push_back(toWindow(node));
  }
  for (const auto* const kind : {"nodes", "floating_nodes"}) {
    if (const auto found = node.find(kind); found != node.end()) {
      for (const auto& each : *found) {
        addWindows(each, process, to);
      }
    }
  }
}

// The number of what is on top there, or 0. Those that float are above the others, and the last
// one is the highest.
std::int64_t topmost(const json& node, const double x, const double y) {
  const auto& place = node.at("rect");
  const double left = place.at("x");
  const double top = place.at("y");
  const bool isIn = x >= left && y >= top && x < left + place.at("width").get<double>() &&
                    y < top + place.at("height").get<double>();
  if (node.contains("pid")) {
    return isIn && node.value("visible", false) ? node.at("id").get<std::int64_t>() : 0;
  }
  for (const auto* const kind : {"floating_nodes", "nodes"}) {
    const auto found = node.find(kind);
    if (found == node.end()) {
      continue;
    }
    for (auto each = found->rbegin(); each != found->rend(); ++each) {
      if (const auto id = topmost(*each, x, y); id != 0) {
        return id;
      }
    }
  }
  return 0;
}

// A keyboard where the first key is the first letter, and so on.
std::string layoutFor(const std::vector<std::uint32_t>& letters) {
  constexpr std::size_t kFirst = 9; // Smaller numbers are not used for keys.
  std::string codes;
  std::string symbols;
  for (std::size_t at = 0; at < letters.size(); ++at) {
    const auto name = "<K" + std::to_string(at) + ">";
    std::array<char, 16> symbol{};
    std::snprintf(symbol.data(), symbol.size(), "U%04X", letters[at]);
    codes += name + " = " + std::to_string(kFirst + at) + ";";
    symbols += "key " + name + " {[" +
               (letters[at] == '\n'   ? "Return"
                : letters[at] == '\t' ? "Tab"
                                      : symbol.data()) +
               "]};";
  }
  return "xkb_keymap { xkb_keycodes \"kapc\" { minimum = 8; maximum = 255;" + codes +
         "}; xkb_types \"kapc\" { include \"complete\" }; xkb_compatibility \"kapc\" { include "
         "\"complete\" }; xkb_symbols \"kapc\" {" +
         symbols + "}; };";
}

// Where the keys are on most keyboards, so that shortcuts are what they are called.
constexpr const char* kUsual =
    "xkb_keymap { xkb_keycodes { include \"evdev+aliases(qwerty)\" }; xkb_types { include "
    "\"complete\" }; xkb_compatibility { include \"complete\" }; xkb_symbols { include "
    "\"pc+us+inet(evdev)\" }; };";

std::vector<std::uint32_t> lettersOf(const std::string& text) {
  std::vector<std::uint32_t> letters;
  for (std::size_t at = 0; at < text.size();) {
    const auto first = static_cast<unsigned char>(text[at++]);
    const int more = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : 0;
    std::uint32_t letter = more == 0 ? first : first & (0x3FU >> more);
    for (int rest = 0; rest < more && at < text.size(); ++rest) {
      letter = letter << 6 | (static_cast<unsigned char>(text[at++]) & 0x3FU);
    }
    letters.push_back(letter);
  }
  return letters;
}

std::uint32_t modifierOf(const input::Key key) {
  // The bits of modifiers in X11, which Wayland took over.
  constexpr std::uint32_t kShift = 1;
  constexpr std::uint32_t kControl = 4;
  constexpr std::uint32_t kAlt = 8;
  constexpr std::uint32_t kSuper = 64;
  constexpr std::array kAll{kControl, kShift, kAlt, kSuper};
  return input::isModifier(key) ? kAll[(key - input::kFirstModifier) % kAll.size()] : 0;
}

} // namespace

struct Sway::State {
  std::string socket;
  std::string seatName;

  wl_display* display{};
  wl_registry* registry{};
  wl_shm* memory{};
  zwlr_virtual_pointer_manager_v1* pointers{};
  zwp_virtual_keyboard_manager_v1* keyboards{};
  zwlr_screencopy_manager_v1* pictures{};
  std::map<wl_seat*, std::string> seats;
  std::map<wl_output*, std::string> outputs;
  zwlr_virtual_pointer_v1* pointer{};
  zwp_virtual_keyboard_v1* keyboard{};
  std::uint32_t time{};

  ~State() {
    if (display != nullptr) {
      wl_display_disconnect(display); // With all that belongs to it.
    }
  }

  void sync() const {
    if (wl_display_roundtrip(display) < 0) {
      throw Problem{"Sway ended"};
    }
  }

  template <typename Thing>
  static Thing* bind(wl_registry* const from, const std::uint32_t name,
                     const wl_interface& interface, const std::uint32_t version) {
    return static_cast<Thing*>(wl_registry_bind(from, name, &interface, version));
  }

  static void add(void* const data, wl_registry* const from, const std::uint32_t name,
                  const char* const interface, const std::uint32_t version) {
    auto& self = *static_cast<State*>(data);
    const std::string_view is{interface};
    if (is == wl_shm_interface.name) {
      self.memory = bind<wl_shm>(from, name, wl_shm_interface, 1);
    } else if (is == zwlr_virtual_pointer_manager_v1_interface.name) {
      self.pointers = bind<zwlr_virtual_pointer_manager_v1>(
          from, name, zwlr_virtual_pointer_manager_v1_interface, 1);
    } else if (is == zwp_virtual_keyboard_manager_v1_interface.name) {
      self.keyboards = bind<zwp_virtual_keyboard_manager_v1>(
          from, name, zwp_virtual_keyboard_manager_v1_interface, 1);
    } else if (is == zwlr_screencopy_manager_v1_interface.name) {
      self.pictures =
          bind<zwlr_screencopy_manager_v1>(from, name, zwlr_screencopy_manager_v1_interface, 1);
    } else if (is == wl_seat_interface.name && version >= 2) {
      static constexpr wl_seat_listener kListener{
          .capabilities = [](void*, wl_seat*, std::uint32_t) {},
          .name = [](void* const to, wl_seat* const seat,
                     const char* const called) { static_cast<State*>(to)->seats[seat] = called; }};
      auto* const seat = bind<wl_seat>(from, name, wl_seat_interface, 2);
      wl_seat_add_listener(seat, &kListener, data);
    } else if (is == wl_output_interface.name && version >= 4) {
      static constexpr wl_output_listener kListener{
          .geometry = [](void*, wl_output*, int, int, int, int, int, const char*, const char*,
                         int) {},
          .mode = [](void*, wl_output*, std::uint32_t, int, int, int) {},
          .done = [](void*, wl_output*) {},
          .scale = [](void*, wl_output*, int) {},
          .name =
              [](void* const to, wl_output* const output, const char* const called) {
                static_cast<State*>(to)->outputs[output] = called;
              },
          .description = [](void*, wl_output*, const char*) {}};
      auto* const output = bind<wl_output>(from, name, wl_output_interface, 4);
      wl_output_add_listener(output, &kListener, data);
    }
  }

  void setLayout(const std::string& layout) const {
    const Shared shared{layout.size() + 1};
    std::memcpy(shared.data(), layout.c_str(), shared.size());
    zwp_virtual_keyboard_v1_keymap(keyboard, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, shared.file(),
                                   static_cast<std::uint32_t>(shared.size()));
    sync();
    std::this_thread::sleep_for(kLayout);
  }
  void key(const std::uint32_t code, const bool down) {
    zwp_virtual_keyboard_v1_key(keyboard, ++time, code,
                                down ? WL_KEYBOARD_KEY_STATE_PRESSED
                                     : WL_KEYBOARD_KEY_STATE_RELEASED);
    sync();
    std::this_thread::sleep_for(kKey);
  }
};

Sway::Sway(const SwayAddress& address, const std::string& seat)
    : state_{std::make_unique<State>()} {
  state_->socket = address.socket;
  state_->seatName = seat.empty() ? "seat0" : seat;
  if (!seat.empty()) {
    // Everything that is plugged in stays with the person.
    run("seat seat0 fallback true");
    run("seat " + seat + " fallback false");
  }
  state_->display = wl_display_connect(address.display.c_str());
  if (state_->display == nullptr) {
    throw Problem{"Sway does not answer"};
  }
  static constexpr wl_registry_listener kListener{
      .global = State::add, .global_remove = [](void*, wl_registry*, std::uint32_t) {}};
  state_->registry = wl_display_get_registry(state_->display);
  wl_registry_add_listener(state_->registry, &kListener, state_.get());
  state_->sync();
  state_->sync(); // Now with their names.
  const auto found = std::ranges::find_if(
      state_->seats, [&](const auto& each) { return each.second == state_->seatName; });
  if (found == state_->seats.end() || state_->pointers == nullptr || state_->keyboards == nullptr ||
      state_->pictures == nullptr || state_->memory == nullptr) {
    throw Problem{"this Sway is too old"};
  }
  state_->pointer =
      zwlr_virtual_pointer_manager_v1_create_virtual_pointer(state_->pointers, found->first);
  state_->keyboard =
      zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(state_->keyboards, found->first);
  state_->setLayout(kUsual);
}

Sway::~Sway() = default;

void Sway::run(const std::string& command) {
  const auto answers = ask(state_->socket, Ask::run, command);
  for (const auto& answer : answers) {
    if (!answer.value("success", false)) {
      throw Problem{"Sway says " + answer.value("error", "no")};
    }
  }
}

std::optional<Sway::Window> Sway::find(const std::uint32_t process, const std::string& title) {
  std::vector<Window> all;
  addWindows(ask(state_->socket, Ask::tree), process, all);
  const auto same = std::ranges::find(all, title, &Window::title);
  if (same != all.end()) {
    return *same;
  }
  return all.size() == 1 ? std::optional{all.front()} : std::nullopt;
}

bool Sway::isOnTop(const Window& window, const double x, const double y) {
  return topmost(ask(state_->socket, Ask::tree), x, y) == window.id;
}

bool Sway::hasKeyboard(const Window& window) {
  const auto seats = ask(state_->socket, Ask::seats);
  return std::ranges::any_of(seats, [&](const auto& seat) {
    return seat.value("name", "") == state_->seatName && seat.value("focus", 0L) == window.id;
  });
}

video::Picture Sway::picture(const Window& window) {
  struct Frame {
    std::uint32_t format{};
    int width{};
    int height{};
    int stride{};
    bool isFlipped{};
    bool isReady{};
    bool isOver{};
  } frame;
  const auto outputs = ask(state_->socket, Ask::outputs);
  for (const auto& output : outputs) {
    const auto& place = output.at("rect");
    const int left = window.left - place.at("x").get<int>();
    const int top = window.top - place.at("y").get<int>();
    const bool isThere = left >= 0 && top >= 0 && left < place.at("width").get<int>() &&
                         top < place.at("height").get<int>();
    const auto named = std::ranges::find_if(
        state_->outputs, [&](const auto& each) { return each.second == output.value("name", ""); });
    if (!isThere || named == state_->outputs.end()) {
      continue;
    }
    static constexpr zwlr_screencopy_frame_v1_listener kListener{
        .buffer =
            [](void* const to, zwlr_screencopy_frame_v1*, const std::uint32_t format,
               const std::uint32_t width, const std::uint32_t height, const std::uint32_t stride) {
              auto& self = *static_cast<Frame*>(to);
              self.format = format;
              self.width = static_cast<int>(width);
              self.height = static_cast<int>(height);
              self.stride = static_cast<int>(stride);
            },
        .flags =
            [](void* const to, zwlr_screencopy_frame_v1*, const std::uint32_t flags) {
              static_cast<Frame*>(to)->isFlipped =
                  (flags & ZWLR_SCREENCOPY_FRAME_V1_FLAGS_Y_INVERT) != 0;
            },
        .ready =
            [](void* const to, zwlr_screencopy_frame_v1*, std::uint32_t, std::uint32_t,
               std::uint32_t) {
              static_cast<Frame*>(to)->isReady = static_cast<Frame*>(to)->isOver = true;
            },
        .failed = [](void* const to,
                     zwlr_screencopy_frame_v1*) { static_cast<Frame*>(to)->isOver = true; },
        .damage = nullptr,
        .linux_dmabuf = nullptr,
        .buffer_done = nullptr};
    auto* const request = zwlr_screencopy_manager_v1_capture_output_region(
        state_->pictures, 0, named->first, left, top, window.width, window.height);
    zwlr_screencopy_frame_v1_add_listener(request, &kListener, &frame);
    state_->sync();
    if (frame.width == 0 || frame.isOver) {
      zwlr_screencopy_frame_v1_destroy(request);
      break;
    }
    const Shared shared{static_cast<std::size_t>(frame.stride) *
                        static_cast<std::size_t>(frame.height)};
    auto* const pool =
        wl_shm_create_pool(state_->memory, shared.file(), static_cast<int>(shared.size()));
    auto* const buffer =
        wl_shm_pool_create_buffer(pool, 0, frame.width, frame.height, frame.stride, frame.format);
    zwlr_screencopy_frame_v1_copy(request, buffer);
    while (!frame.isOver && wl_display_dispatch(state_->display) >= 0) {
    }
    std::vector<std::uint32_t> pixels;
    pixels.reserve(static_cast<std::size_t>(frame.width) * static_cast<std::size_t>(frame.height));
    const bool isBlueLast =
        frame.format == WL_SHM_FORMAT_XBGR8888 || frame.format == WL_SHM_FORMAT_ABGR8888;
    for (int row = 0; row < frame.height; ++row) {
      const int from = frame.isFlipped ? frame.height - 1 - row : row;
      const auto* const line = shared.data() + static_cast<std::ptrdiff_t>(from) * frame.stride;
      for (int column = 0; column < frame.width; ++column) {
        std::uint32_t pixel{};
        std::memcpy(&pixel, line + static_cast<std::ptrdiff_t>(column) * 4, sizeof(pixel));
        if (isBlueLast) {
          pixel = (pixel & 0xFF00FF00) | (pixel & 0xFF) << 16 | (pixel >> 16 & 0xFF);
        }
        pixels.push_back(pixel | 0xFF000000);
      }
    }
    wl_buffer_destroy(buffer);
    wl_shm_pool_destroy(pool);
    zwlr_screencopy_frame_v1_destroy(request);
    if (frame.isReady) {
      return video::fromPixels(pixels, {frame.width, frame.height});
    }
  }
  throw Problem{"there is no picture of this window"};
}

void Sway::move(const double x, const double y) {
  int left = INT_MAX;
  int top = INT_MAX;
  int right = INT_MIN;
  int bottom = INT_MIN;
  for (const auto& output : ask(state_->socket, Ask::outputs)) {
    const auto& place = output.at("rect");
    const int outputLeft = place.at("x");
    const int outputTop = place.at("y");
    left = std::min(left, outputLeft);
    top = std::min(top, outputTop);
    right = std::max(right, outputLeft + place.at("width").get<int>());
    bottom = std::max(bottom, outputTop + place.at("height").get<int>());
  }
  if (right <= left || bottom <= top) {
    throw Problem{"Sway has no screen"};
  }
  constexpr double kParts = 16; // Of a pixel.
  const auto along = [&](const double at, const int first) {
    return static_cast<std::uint32_t>(std::max(0.0, (at - first) * kParts));
  };
  zwlr_virtual_pointer_v1_motion_absolute(state_->pointer, ++state_->time, along(x, left),
                                          along(y, top),
                                          static_cast<std::uint32_t>((right - left) * kParts),
                                          static_cast<std::uint32_t>((bottom - top) * kParts));
  zwlr_virtual_pointer_v1_frame(state_->pointer);
  state_->sync();
}

void Sway::button(const input::Button button, const bool down) {
  constexpr std::array<std::uint32_t, 6> kCodes{0,          BTN_LEFT, BTN_RIGHT,
                                                BTN_MIDDLE, BTN_SIDE, BTN_EXTRA};
  zwlr_virtual_pointer_v1_button(
      state_->pointer, ++state_->time, kCodes[static_cast<std::size_t>(button)],
      down ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED);
  zwlr_virtual_pointer_v1_frame(state_->pointer);
  state_->sync();
}

void Sway::scroll(const int right, const int down) {
  constexpr double kUnitsInStep = 15; // As programs expect them from a mouse.
  const auto turn = [&](const wl_pointer_axis axis, const int by) {
    if (by != 0) {
      zwlr_virtual_pointer_v1_axis_source(state_->pointer, WL_POINTER_AXIS_SOURCE_WHEEL);
      zwlr_virtual_pointer_v1_axis_discrete(
          state_->pointer, ++state_->time, axis,
          wl_fixed_from_double(kUnitsInStep * by / input::kScrollStep), by / input::kScrollStep);
    }
  };
  turn(WL_POINTER_AXIS_VERTICAL_SCROLL, down);
  turn(WL_POINTER_AXIS_HORIZONTAL_SCROLL, right);
  zwlr_virtual_pointer_v1_frame(state_->pointer);
  state_->sync();
}

void Sway::press(const std::vector<input::Key>& keys) {
  std::uint32_t held = 0;
  const auto send = [&](const input::Key key, const bool down) {
    const auto code = input::toCode(key);
    if (!code) {
      throw Problem{"this key is not for a window"};
    }
    held = down ? held | modifierOf(key) : held & ~modifierOf(key);
    state_->key(static_cast<std::uint32_t>(*code), down);
    zwp_virtual_keyboard_v1_modifiers(state_->keyboard, held, 0, 0, 0);
    state_->sync();
  };
  for (const auto key : keys) {
    send(key, true);
  }
  for (auto key = keys.rbegin(); key != keys.rend(); ++key) {
    send(*key, false);
  }
}

void Sway::write(const std::string& text) {
  constexpr std::size_t kMostKeys = 200; // On one keyboard.
  const auto letters = lettersOf(text);
  for (std::size_t at = 0; at < letters.size();) {
    std::vector<std::uint32_t> layout;
    std::vector<std::uint32_t> codes;
    for (; at < letters.size(); ++at) {
      auto known = std::ranges::find(layout, letters[at]);
      if (known == layout.end()) {
        if (layout.size() == kMostKeys) {
          break;
        }
        known = layout.insert(layout.end(), letters[at]);
      }
      codes.push_back(static_cast<std::uint32_t>(known - layout.begin()) + 1);
    }
    state_->setLayout(layoutFor(layout));
    for (const auto code : codes) {
      state_->key(code, true);
      state_->key(code, false);
    }
  }
  state_->setLayout(kUsual);
}

} // namespace behind
