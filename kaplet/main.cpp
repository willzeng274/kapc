#include "conversation.hpp"
#include "events.hpp"

#include <desk.hpp>
#include <desktop/permission.hpp>
#include <here.hpp>
#include <talks.hpp>

#include <SDL3/SDL.h>

#include <csignal>
#include <cstdlib>
#include <exception>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

constexpr std::string_view kUsage =
    "kaplet               let the computers that are paired with this one use it\n"
    "kaplet pair <host>   the same, and pair with another one first\n";

volatile std::sig_atomic_t isStopped = 0;

// What other threads want done on the main one.
class Tasks {
public:
  void add(std::function<void()> task) {
    const std::lock_guard lock{mutex_};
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

void tellWhatIsMissing() {
  using desktop::Permission;
  if (!desktop::isAllowed(Permission::seeScreen)) {
    std::cout << "macOS does not let kaplet record the screen yet.\n";
    desktop::ask(Permission::seeScreen);
  }
  if (!desktop::isAllowed(Permission::useInput)) {
    std::cout << "macOS does not let kaplet use the mouse and the keyboard yet.\n";
    desktop::ask(Permission::useInput);
  }
}

void run(const std::string& host) {
  kaplet::Events events;
  const auto folder = app::folder();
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
  kaplet::Conversation conversation{
      [&node](auto task) { node->tell(std::move(task)); },
      [](const std::string& line) { std::cout << line << std::endl; }};
  node = std::make_unique<app::NodeThread>(
      app::kPort, loaded.settings, app::loadTalks(folder / "messages"),
      app::Node::Parts{.onView =
                           [&](app::View view) {
                             tasks->add([&, view = std::move(view)] {
                               desk->set(view);
                               conversation.set(view);
                             });
                           },
                       .onPicture = [](const auto&, const auto&) {},
                       .onCopied =
                           [&](clipboard::Content content) {
                             tasks->add(
                                 [&, content = std::move(content)] { desk->write(content); });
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
                           }});
  desk = std::make_unique<app::Desk>(*node);

  std::cout << "This computer is " << loaded.settings.name << ". Control and C ends kaplet.\n";
  tellWhatIsMissing();
  if (!host.empty()) {
    node->tell([host](app::Node& each) { each.pair(host); });
  }
  std::thread{[tasks, &conversation] {
    for (std::string line; std::getline(std::cin, line);) {
      tasks->add([&conversation, line] { conversation.answer(line); });
    }
    tasks->add([&conversation] { conversation.leave(); });
  }}.detach();

  while (isStopped == 0) {
    tasks->run();
    events.handle(desk->look());
  }
}

} // namespace

int main(const int count, char** const arguments) {
  const std::vector<std::string> given{arguments + 1, arguments + count};
  const bool pairs = given.size() == 2 && given[0] == "pair";
  if (!given.empty() && !pairs) {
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
  int result = EXIT_SUCCESS;
  try {
    run(pairs ? given[1] : std::string{});
  } catch (const std::exception& error) {
    std::cerr << "kaplet cannot start: " << error.what() << '\n';
    result = EXIT_FAILURE;
  }
  SDL_Quit();
  // The thread that reads lines still holds the input, and a usual exit would wait for it.
  std::cout.flush();
  std::_Exit(result);
}
