#include "conversation.hpp"
#include "events.hpp"
#include "itself.hpp"
#include "update.hpp"
#include "updater.hpp"

#include <desk.hpp>
#include <desktop/permission.hpp>
#include <here.hpp>
#include <input/stop_key.hpp>
#include <journal/journal.hpp>
#include <requests.hpp>
#include <run.hpp>
#include <started.hpp>
#include <talks.hpp>

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <exception>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

constexpr std::string_view kUsage =
    "kaplet                     let the computers that are paired with this one use it\n"
    "kaplet join <invitation>   the same, and accept an invitation first\n"
    "kaplet pair <host>         the same, and pair with a code first\n"
    "kaplet invite [address]    the same, and invite another computer first\n"
    "kaplet update              get the newest version\n";

#ifdef __APPLE__
constexpr std::string_view kStopKeys = "Control, Option, Command and Escape";
#else
constexpr std::string_view kStopKeys = "Control, Alt, Windows and Escape";
#endif

volatile std::sig_atomic_t isStopped = 0;

// What other threads want done on the main one.
class Tasks {
public:
  void add(std::function<void()> task) {
    const std::scoped_lock lock{mutex_};
    tasks_.push_back(std::move(task));
  }
  void run() {
    std::unique_lock lock{mutex_};
    const auto tasks = std::exchange(tasks_, {});
    lock.unlock();
    for (const auto& task : tasks) {
      task();
    }
  }

private:
  std::mutex mutex_;
  std::vector<std::function<void()>> tasks_;
};

// Long enough to send the invitation to someone.
constexpr auto kInvitedFor = std::chrono::hours{1};
constexpr auto kLookAtPermissionsEvery = std::chrono::seconds{1};

// macOS asks for the local network by itself, as soon as a program uses it. Whether to be
// administrator was asked at the start.
void ask(const desktop::Permission permission) {
  if (permission != desktop::Permission::localNetwork &&
      permission != desktop::Permission::administrators) {
    desktop::ask(permission);
  }
}

struct Wish {
  std::string pairWith{};
  std::optional<session::Invitation> join{};
  bool invites{};
  std::string address{};
};

// Returns whether to start again.
bool run(const Wish& wish) {
  kaplet::Events events;
  const auto folder = app::folder();
  const app::Run thisRun{folder, "kaplet", KAPC_VERSION};
  auto loaded = app::load(folder / "settings");
  if (loaded.isDamaged) {
    std::cout << "The settings could not be read, so every computer has to be paired again.\n";
  }
  if (loaded.settings.name.empty()) {
    loaded.settings.name = app::computerName();
    app::save(loaded.settings, folder / "settings");
  }

  // Shared, because the thread that reads lines cannot be stopped.
  const auto tasks = std::make_shared<Tasks>();
  std::unique_ptr<app::NodeThread> node;
  std::unique_ptr<app::Desk> desk;
  const auto write = [](const std::string& line) { std::cout << line << std::endl; };
  kaplet::Conversation conversation{[&node](auto task) { node->tell(std::move(task)); }, write};
  app::Requests requests{desktop::needs, ask, write};
  std::vector<desktop::Permission> needed;
  bool isQuiet = true;
  node = std::make_unique<app::NodeThread>(
      app::kPort, loaded.settings, app::loadTalks(folder / "messages"),
      app::Node::Parts{
          .onView =
              [&](app::View view) {
                tasks->add([&, view = std::move(view)] {
                  desk->set(view);
                  conversation.set(view);
                  isQuiet = app::isQuiet(view);
                  needed = app::neededFor(view, true);
                });
              },
          .onPicture = [](const auto&, const auto&) {},
          .onCopied =
              [&](clipboard::Content content) {
                tasks->add([&, content = std::move(content)] { desk->write(content); });
              },
          .onSettings =
              [&folder](const app::Settings& settings) {
                app::save(settings, folder / "settings");
              },
          .onTalk =
              [&folder](const net::Key& key, const session::Talk& talk) {
                app::saveTalk(key, talk, folder / "messages");
              },
          .onNotice =
              [&](const app::Notice& notice) {
                tasks->add([&, notice] { conversation.on(notice); });
              },
          .isFirstTime = [started = std::make_shared<app::Started>(folder / "commands")](
                             const auto& id) { return started->isFirstTime(id); },
          .takesCalls = false});
  desk = std::make_unique<app::Desk>(*node);

  std::cout << "This computer is " << loaded.settings.name << ". Control and C ends kaplet.\n";
  node->tell([wish, name = app::computerName(), write](app::Node& each) {
    if (!wish.pairWith.empty()) {
      each.pair(wish.pairWith);
    }
    if (wish.join) {
      each.join(*wish.join);
    }
    if (wish.invites) {
      each.invite({wish.address.empty() ? name + ".local" : wish.address}, kInvitedFor,
                  [&](const auto& invitation) {
                    write("For one computer, and for an hour. Whoever has it can pair:\n\n"
                          "kaplet join " +
                          session::toText(invitation) + "\n");
                  });
    }
  });
  std::thread{[tasks, &conversation] {
    for (std::string line; std::getline(std::cin, line);) {
      tasks->add([&conversation, line] { conversation.answer(line); });
    }
    tasks->add([&conversation] { conversation.leave(); });
  }}.detach();

  input::StopKey stopKey;
  if (stopKey.works()) {
    write(std::string{kStopKeys} + " together stop everyone who uses this computer.");
  }
  kaplet::Updater updater{write};
  bool isClosed = false;
  auto lookAt = net::Clock::now();
  while (isStopped == 0) {
    tasks->run();
    if (stopKey.wasPressed()) {
      isClosed = !isClosed;
      node->tell([isClosed](app::Node& each) { each.close(isClosed); });
      write(isClosed ? "Stopped. Nobody can use this computer until you press the same keys again."
                     : "Others can use this computer again.");
    }
    if (const auto now = net::Clock::now(); now >= lookAt) {
      lookAt = now + kLookAtPermissionsEvery;
      requests.look(needed);
      if (updater.look(isQuiet, now)) {
        return true;
      }
      if (requests.isWaitingFor(desktop::Permission::seeScreen) && kaplet::wouldSeeScreen()) {
        write("It is allowed now. Starting again, because macOS wants that.");
        return true;
      }
    }
    events.handle(desk->look());
  }
  return false;
}

} // namespace

int main(const int count, char** const arguments) {
  if (count == 2 && std::string_view{arguments[1]} == kaplet::kMaySeeScreen) {
    return desktop::isAllowed(desktop::Permission::seeScreen) ? EXIT_SUCCESS : EXIT_FAILURE;
  }
  const std::string_view step = count == 3 ? arguments[2] : "";
  const bool prepares = step == kaplet::kPrepare;
  const bool applies = step == kaplet::kApply;
  if (count >= 2 && std::string_view{arguments[1]} == "update" &&
      (count == 2 || prepares || applies)) {
    try {
      const auto folder = app::folder() / "update";
      const bool didSomething = prepares  ? kaplet::prepare(folder)
                                : applies ? kaplet::applyPrepared(folder)
                                          : kaplet::update();
      return didSomething && count == 3 ? kaplet::kUpdated : EXIT_SUCCESS;
    } catch (const std::exception& error) {
      std::cerr << "kaplet was not updated: " << error.what() << ".\n";
      return EXIT_FAILURE;
    }
  }
  kaplet::actForItself(arguments);
  // Otherwise others could see windows that they cannot use, without knowing why.
  if (!desktop::isAllowed(desktop::Permission::administrators) && desktop::startAsAdministrator()) {
    return EXIT_SUCCESS; // It goes on in a window of its own.
  }
  const std::vector<std::string> given{arguments + 1, arguments + count};
  const std::string what = given.empty() ? "" : given[0];
  const std::string with = given.size() == 2 ? given[1] : "";
  Wish wish;
  if (what == "pair" && !with.empty()) {
    wish.pairWith = with;
  } else if (what == "join" && !with.empty()) {
    wish.join = session::toInvitation(with);
    if (!wish.join) {
      std::cerr << "This is not a whole invitation. It starts with kaplet: and has no spaces.\n";
      return EXIT_FAILURE;
    }
  } else if (what == "invite" && given.size() <= 2) {
    wish.invites = true;
    wish.address = with;
  } else if (!given.empty()) {
    std::cerr << kUsage;
    return EXIT_FAILURE;
  }
  std::signal(SIGINT, [](int) { isStopped = 1; });
  std::signal(SIGTERM, [](int) { isStopped = 1; });
  SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
  SDL_SetHint(SDL_HINT_AUDIO_INCLUDE_MONITORS, "1");
  if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
    std::cerr << "There is no sound: " << SDL_GetError() << '\n';
  }
  kaplet::rememberItself();
  int result = EXIT_SUCCESS;
  bool startsAgain = false;
  try {
    startsAgain = run(wish);
  } catch (const std::exception& error) {
    std::cerr << "kaplet cannot start: " << error.what() << '\n';
    result = EXIT_FAILURE;
  }
  SDL_Quit();
  // The thread that reads lines still holds the input, and a usual exit would wait for it.
  std::cout.flush();
  if (startsAgain) {
    kaplet::startAgain();
  }
  std::_Exit(result);
}
