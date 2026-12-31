#include <desktop/portal.hpp>

#include <systemd/sd-bus.h>

#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>

namespace desktop {
namespace {

namespace fs = std::filesystem;

constexpr const char* kPortal = "org.freedesktop.portal.Desktop";
constexpr const char* kObject = "/org/freedesktop/portal/desktop";
constexpr const char* kRemote = "org.freedesktop.portal.RemoteDesktop";
constexpr const char* kCast = "org.freedesktop.portal.ScreenCast";

// Bits and numbers of the portals.
constexpr std::uint32_t kKeyboardAndPointer = 1 | 2;
constexpr std::uint32_t kMonitors = 1;
constexpr std::uint32_t kPointerInPicture = 2;
constexpr std::uint32_t kUntilTakenBack = 2;

struct Free {
  void operator()(sd_bus* bus) const { sd_bus_flush_close_unref(bus); }
  void operator()(sd_bus_message* message) const { sd_bus_message_unref(message); }
};
using Bus = std::unique_ptr<sd_bus, Free>;
using Message = std::unique_ptr<sd_bus_message, Free>;

// What the desktop gave to be shown next time, so that it does not ask again.
fs::path tokenFile() {
  const char* const state = std::getenv("XDG_STATE_HOME");
  const char* const home = std::getenv("HOME");
  return (state != nullptr && *state != '\0'
              ? fs::path{state}
              : fs::path{home == nullptr ? "" : home} / ".local" / "state") /
         "kapc" / "wayland";
}

std::string readToken() {
  std::string token;
  std::ifstream{tokenFile()} >> token;
  return token;
}

void storeToken(const std::string& token) {
  std::error_code ignored;
  fs::create_directories(tokenFile().parent_path(), ignored);
  std::ofstream{tokenFile()} << token;
  fs::permissions(tokenFile(), fs::perms::owner_read | fs::perms::owner_write, ignored);
}

// One entry of the options that every function of the portal takes.
void add(sd_bus_message* const message, const char* const name, const char* const value) {
  sd_bus_message_append(message, "{sv}", name, "s", value);
}
void add(sd_bus_message* const message, const char* const name, const std::uint32_t value) {
  sd_bus_message_append(message, "{sv}", name, "u", value);
}
void add(sd_bus_message* const message, const char* const name, const bool value) {
  sd_bus_message_append(message, "{sv}", name, "b", static_cast<int>(value));
}

// Calls it with each name in a dictionary, and skips what it did not read.
void forEach(sd_bus_message* const message, const std::function<void(const std::string&)>& read) {
  if (sd_bus_message_enter_container(message, 'a', "{sv}") <= 0) {
    return;
  }
  while (sd_bus_message_enter_container(message, 'e', "sv") > 0) {
    const char* name = nullptr;
    sd_bus_message_read(message, "s", &name);
    const char* contents = nullptr;
    char type{};
    sd_bus_message_peek_type(message, &type, &contents);
    sd_bus_message_enter_container(message, 'v', contents);
    read(name);
    while (sd_bus_message_at_end(message, 0) == 0) {
      sd_bus_message_skip(message, nullptr);
    }
    sd_bus_message_exit_container(message);
    sd_bus_message_exit_container(message);
  }
  sd_bus_message_exit_container(message);
}

} // namespace

bool usesWayland() {
  const char* const display = std::getenv("WAYLAND_DISPLAY");
  return display != nullptr && *display != '\0';
}

bool isSessionLocked() {
  static std::mutex mutex;
  static Bus bus;
  const std::scoped_lock lock{mutex};
  if (!bus) {
    sd_bus* opened = nullptr;
    if (sd_bus_open_system(&opened) < 0) {
      return false;
    }
    bus.reset(opened);
  }
  int isLocked = 0;
  if (sd_bus_get_property_trivial(
          bus.get(), "org.freedesktop.login1", "/org/freedesktop/login1/session/auto",
          "org.freedesktop.login1.Session", "LockedHint", nullptr, 'b', &isLocked) < 0 &&
      sd_bus_is_open(bus.get()) <= 0) {
    bus.reset();
  }
  return isLocked != 0;
}

struct Portal::Connection {
  std::mutex mutex; // For all of these. A bus is only for one thread at a time.
  Bus bus;
  std::string session;
  std::vector<Stream> streams;
  std::atomic<State> state{State::closed};
  std::atomic<bool> usesInput{};
  std::atomic<bool> isOver{};
  std::atomic<bool> scrollsWrong{};
  int requests{};
  std::thread asking;

  ~Connection() {
    isOver = true;
    if (asking.joinable()) {
      asking.join();
    }
  }

  [[nodiscard]] Message make(const char* const interface, const char* const function) const {
    sd_bus_message* message = nullptr;
    sd_bus_message_new_method_call(bus.get(), &message, kPortal, kObject, interface, function);
    return Message{message};
  }

  // The answer comes as a signal, after the user decided. Nothing if that is no, or if it did
  // not work.
  Message request(const char* const interface, const char* const function,
                  const std::function<void(sd_bus_message*)>& arguments,
                  const std::function<void(sd_bus_message*)>& options) {
    // The name of the signal is known before, so it cannot be missed.
    const auto token = "kapc" + std::to_string(++requests);
    const char* unique = nullptr;
    sd_bus_get_unique_name(bus.get(), &unique);
    std::string sender{unique + 1};
    for (auto& letter : sender) {
      letter = letter == '.' ? '_' : letter;
    }
    const auto path = std::string{kObject} + "/request/" + sender + "/" + token;
    Message answer;
    sd_bus_slot* slot = nullptr;
    sd_bus_match_signal(
        bus.get(), &slot, kPortal, path.c_str(), "org.freedesktop.portal.Request", "Response",
        [](sd_bus_message* message, void* to, sd_bus_error*) {
          static_cast<Message*>(to)->reset(sd_bus_message_ref(message));
          return 0;
        },
        &answer);
    const auto call = make(interface, function);
    arguments(call.get());
    sd_bus_message_open_container(call.get(), 'a', "{sv}");
    add(call.get(), "handle_token", token.c_str());
    options(call.get());
    sd_bus_message_close_container(call.get());
    const bool isSent = sd_bus_call(bus.get(), call.get(), 0, nullptr, nullptr) >= 0;
    constexpr std::uint64_t kLookEvery = 100'000; // Microseconds
    while (isSent && !answer && !isOver) {
      if (sd_bus_process(bus.get(), nullptr) == 0) {
        sd_bus_wait(bus.get(), kLookEvery);
      }
    }
    sd_bus_slot_unref(slot);
    std::uint32_t refused = 1;
    if (answer) {
      sd_bus_message_read(answer.get(), "u", &refused);
    }
    return refused == 0 ? std::move(answer) : nullptr;
  }

  // The portal of KDE Plasma up to 6.6 scrolls up instead of down, and takes a step of a wheel for
  // a tenth of one. The next one sends all input in another way.
  [[nodiscard]] bool findScrollsWrong() const {
    Message answer;
    sd_bus_message* message = nullptr;
    if (sd_bus_call_method(bus.get(), "org.kde.KWin", "/KWin", "org.kde.KWin", "supportInformation",
                           nullptr, &message, "") < 0) {
      return false; // Another desktop.
    }
    answer.reset(message);
    const char* text = "";
    sd_bus_message_read(answer.get(), "s", &text);
    constexpr const char* kVersion = "KWin version: ";
    const char* const version = std::strstr(text, kVersion);
    int major = 0;
    int minor = 0;
    return version != nullptr &&
           std::sscanf(version + std::strlen(kVersion), "%d.%d", &major, &minor) == 2 &&
           std::pair{major, minor} <= std::pair{6, 6};
  }

  // Returns once the user answered. The token is what the desktop gave the last time.
  State open(const std::string& token) {
    sd_bus* opened = nullptr;
    if (sd_bus_open_user(&opened) < 0) {
      return State::refused;
    }
    bus.reset(opened);
    scrollsWrong = findScrollsWrong();
    const auto nothing = [](sd_bus_message*) {};
    const auto created = request(kRemote, "CreateSession", nothing, [](auto* const options) {
      add(options, "session_handle_token", "kapc");
    });
    if (!created) {
      return State::refused;
    }
    forEach(created.get(), [&](const std::string& name) {
      if (name == "session_handle") {
        const char* handle = nullptr;
        sd_bus_message_read(created.get(), "s", &handle);
        session = handle;
      }
    });
    const auto forSession = [&](sd_bus_message* const message) {
      sd_bus_message_append(message, "o", session.c_str());
    };
    if (!request(kRemote, "SelectDevices", forSession,
                 [&](auto* const options) {
                   add(options, "types", kKeyboardAndPointer);
                   add(options, "persist_mode", kUntilTakenBack);
                   if (!token.empty()) {
                     add(options, "restore_token", token.c_str());
                   }
                 }) ||
        !request(kCast, "SelectSources", forSession, [](auto* const options) {
          add(options, "types", kMonitors);
          add(options, "multiple", true);
          add(options, "cursor_mode", kPointerInPicture);
        })) {
      return State::refused;
    }
    const auto started = request(
        kRemote, "Start",
        [&](auto* const message) { sd_bus_message_append(message, "os", session.c_str(), ""); },
        nothing);
    if (!started) {
      return State::refused;
    }
    forEach(started.get(), [&](const std::string& name) {
      if (name == "restore_token") {
        const char* next = nullptr;
        sd_bus_message_read(started.get(), "s", &next);
        storeToken(next);
      } else if (name == "devices") {
        std::uint32_t devices = 0;
        sd_bus_message_read(started.get(), "u", &devices);
        usesInput = (devices & kKeyboardAndPointer) == kKeyboardAndPointer;
      } else if (name == "streams") {
        readStreams(started.get());
      }
    });
    return streams.empty() ? State::refused : State::open;
  }

  void readStreams(sd_bus_message* const message) {
    sd_bus_message_enter_container(message, 'a', "(ua{sv})");
    while (sd_bus_message_enter_container(message, 'r', "ua{sv}") > 0) {
      Stream stream;
      sd_bus_message_read(message, "u", &stream.node);
      forEach(message, [&](const std::string& name) {
        if (name == "position") {
          sd_bus_message_read(message, "(ii)", &stream.left, &stream.top);
        } else if (name == "size") {
          sd_bus_message_read(message, "(ii)", &stream.width, &stream.height);
        }
      });
      sd_bus_message_exit_container(message);
      streams.push_back(stream);
    }
    sd_bus_message_exit_container(message);
  }

  // Waits until the portal has it, because it works on several at once, and keys that overtake
  // each other write something else. If the desktop ended the session, or the user did, this
  // notices.
  void tell(const char* const function, const std::function<void(sd_bus_message*)>& arguments) {
    constexpr std::uint64_t kPatience = 1'000'000; // Microseconds
    const std::scoped_lock lock{mutex};
    if (state != State::open) {
      return;
    }
    const auto call = make(kRemote, function);
    sd_bus_message_append(call.get(), "oa{sv}", session.c_str(), 0);
    arguments(call.get());
    if (sd_bus_call(bus.get(), call.get(), kPatience, nullptr, nullptr) < 0) {
      close();
    }
  }

  // The lock has to be held.
  void lookForEnd() {
    while (state == State::open) {
      const int more = sd_bus_process(bus.get(), nullptr);
      if (more < 0) {
        close();
      }
      if (more <= 0) {
        return;
      }
    }
  }
  void close() {
    state = State::closed;
    usesInput = false;
    streams.clear();
    session.clear();
  }
};

Portal::Portal() : connection_{std::make_unique<Connection>()} {}
Portal::~Portal() = default;

Portal& Portal::shared() {
  static Portal portal;
  return portal;
}

Portal::State Portal::state() {
  auto& each = *connection_;
  if (each.state == State::open) {
    const std::scoped_lock lock{each.mutex};
    each.lookForEnd();
  }
  return each.state;
}

bool Portal::usesInput() {
  return state() == State::open && connection_->usesInput;
}

void Portal::askForScreen() {
  if (state() != State::open) {
    ask(false);
  }
}

void Portal::askForInput() {
  if (!usesInput()) {
    ask(state() == State::open);
  }
}

void Portal::ask(const bool isInputMissing) {
  auto& each = *connection_;
  if (each.state == State::asking) {
    return; // Without the lock, which is held as long as the user thinks about it.
  }
  const std::scoped_lock lock{each.mutex};
  each.state = State::asking;
  if (each.asking.joinable()) {
    each.asking.join();
  }
  each.asking = std::thread{[&each, isInputMissing] {
    const std::scoped_lock inner{each.mutex};
    each.close();
    each.state = State::asking;
    // With the token the desktop would give the same again, without a question. After a no, that
    // is what the user wants.
    auto result = each.open(isInputMissing ? "" : readToken());
    if (isInputMissing && result == State::refused && !each.isOver) {
      result = each.open(readToken());
    }
    if (result == State::open) {
      sd_bus_match_signal(
          each.bus.get(), nullptr, kPortal, each.session.c_str(), "org.freedesktop.portal.Session",
          "Closed",
          [](sd_bus_message*, void* to, sd_bus_error*) {
            static_cast<Connection*>(to)->close();
            return 0;
          },
          &each);
    }
    each.state = result;
  }};
}

std::vector<Portal::Stream> Portal::streams() {
  auto& each = *connection_;
  if (each.state != State::open) {
    return {};
  }
  const std::scoped_lock lock{each.mutex};
  return each.streams;
}

int Portal::openPipeWire() {
  auto& each = *connection_;
  if (each.state != State::open) {
    return -1;
  }
  const std::scoped_lock lock{each.mutex};
  const auto call = each.make(kCast, "OpenPipeWireRemote");
  sd_bus_message_append(call.get(), "oa{sv}", each.session.c_str(), 0);
  sd_bus_message* answer = nullptr;
  int descriptor = -1;
  if (sd_bus_call(each.bus.get(), call.get(), 0, nullptr, &answer) >= 0) {
    sd_bus_message_read(answer, "h", &descriptor);
    descriptor = dup(descriptor); // The other one ends with the message.
  }
  sd_bus_message_unref(answer);
  return descriptor;
}

void Portal::move(const double x, const double y) {
  for (const auto& stream : streams()) {
    if (x >= stream.left && x < stream.left + stream.width && y >= stream.top &&
        y < stream.top + stream.height) {
      return connection_->tell("NotifyPointerMotionAbsolute", [&](auto* const message) {
        sd_bus_message_append(message, "udd", stream.node, x - stream.left, y - stream.top);
      });
    }
  }
}

void Portal::moveBy(const double right, const double down) {
  connection_->tell("NotifyPointerMotion", [&](auto* const message) {
    sd_bus_message_append(message, "dd", right, down);
  });
}

void Portal::button(const int code, const bool down) {
  connection_->tell("NotifyPointerButton", [&](auto* const message) {
    sd_bus_message_append(message, "iu", code, static_cast<std::uint32_t>(down));
  });
}

void Portal::key(const int code, const bool down) {
  connection_->tell("NotifyKeyboardKeycode", [&](auto* const message) {
    sd_bus_message_append(message, "iu", code, static_cast<std::uint32_t>(down));
  });
}

void Portal::scroll(const int right, const int down) {
  constexpr std::uint32_t kVertical = 0;
  constexpr std::uint32_t kHorizontal = 1;
  for (const auto& [axis, steps] : {std::pair{kVertical, down}, std::pair{kHorizontal, right}}) {
    if (steps != 0) {
      constexpr int kTenths = 10; // Some portals count in these.
      connection_->tell("NotifyPointerAxisDiscrete", [&](auto* const message) {
        sd_bus_message_append(message, "ui", axis,
                              connection_->scrollsWrong ? kTenths * steps : steps);
      });
    }
  }
}

// Never says that it ended, because then programs let it run out by themselves. The trackpad of the
// other computer did that already.
void Portal::scrollBy(const double right, const double down) {
  connection_->tell("NotifyPointerAxis", [&](auto* const message) {
    sd_bus_message_append(message, "dd", right, connection_->scrollsWrong ? -down : down);
  });
}

void Portal::write(const std::uint32_t symbol) {
  for (const std::uint32_t down : {1U, 0U}) {
    connection_->tell("NotifyKeyboardKeysym", [&](auto* const message) {
      sd_bus_message_append(message, "iu", static_cast<int>(symbol), down);
    });
  }
}

} // namespace desktop
