#include "application.hpp"

#include <desktop/permission.hpp>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <vector>

namespace app {
namespace {

using session::Access;

constexpr int kWidth = 860;
constexpr int kHeight = 600;

// Screens and monitors come and go without telling. Nobody waits for this.
constexpr Uint64 kLookAfterDesktop = 1000;
// macOS does not tell either when someone copies something.
constexpr int kLookAfterClipboard = 200;
constexpr int kNothingToDo = 1000;
constexpr int kRestless = 8;
// Long enough to read it.
constexpr Uint64 kProblem = 10'000;

std::string nameOfThisComputer() {
  std::array<char, 256> name{};
#ifdef _WIN32
  DWORD size = name.size();
  GetComputerNameA(name.data(), &size);
#else
  gethostname(name.data(), name.size() - 1);
#endif
  const std::string full{name.data()};
  return full.empty() ? "Computer" : full.substr(0, full.find('.'));
}

// Two screens, the front one in blue. Can be seen on a light and a dark bar.
SDL_Surface* drawIcon() {
  constexpr int kSize = 36;
  constexpr SDL_Rect kBack{3, 6, 21, 16};
  constexpr SDL_Rect kInside{6, 9, 15, 10};
  constexpr SDL_Rect kGap{10, 13, 26, 20};
  constexpr SDL_Rect kFront{13, 16, 20, 14};
  constexpr Uint32 kGrey = 0xFF8E8E93;
  constexpr Uint32 kBlue = 0xFF0A84FF;
  SDL_Surface* const icon = SDL_CreateSurface(kSize, kSize, SDL_PIXELFORMAT_ARGB8888);
  SDL_FillSurfaceRect(icon, &kBack, kGrey);
  SDL_FillSurfaceRect(icon, &kInside, 0);
  SDL_FillSurfaceRect(icon, &kGap, 0);
  SDL_FillSurfaceRect(icon, &kFront, kBlue);
  return icon;
}

Settings loadSettings(const std::filesystem::path& file) {
  auto settings = load(file);
  if (settings.name.empty()) {
    settings.name = nameOfThisComputer();
    save(settings, file);
  }
  return settings;
}

} // namespace

Application::Application(std::filesystem::path settingsFile, const std::uint16_t port)
    : settingsFile_{std::move(settingsFile)}, wakeEvent_{SDL_RegisterEvents(1)},
      main_{"kapc", kWidth, kHeight}, node_{loadSettings(settingsFile_), parts(port)},
      page_{node_, main_.native()} {
  makeTray();
  desktop::onActivate([this] {
    const bool isAnyVisible = main_.isVisible() || !sessions_.empty();
    if (!isAnyVisible) {
      SDL_ShowWindow(main_.native());
    }
  });
  node_.look();
}

Application::~Application() {
  desktop::onActivate([] {});
  sessions_.clear();
  SDL_DestroyTray(tray_);
}

void Application::wake() const {
  SDL_Event event{};
  event.type = wakeEvent_;
  SDL_PushEvent(&event);
}

// All of these only leave something here, because they come from other threads.
Node::Parts Application::parts(const std::uint16_t port) {
  return {.onChange =
              [this] {
                changed_ = true;
                wake();
              },
          .onPicture =
              [this](const net::Key& key, video::Picture picture) {
                {
                  const std::lock_guard lock{mutex_};
                  pictures_.insert_or_assign(key, std::move(picture));
                }
                wake();
              },
          .onCopied =
              [this](clipboard::Content content) {
                {
                  const std::lock_guard lock{mutex_};
                  copied_ = std::move(content);
                }
                wake();
              },
          .onSettings = [file = settingsFile_](
                            const Settings& settings) { static_cast<void>(save(settings, file)); },
          .onFailed =
              [this](const std::string& name) {
                {
                  const std::lock_guard lock{mutex_};
                  problem_ = "It did not work with " + name + ".";
                  problemUntil_ = SDL_GetTicks() + kProblem;
                }
                wake();
              },
          .port = port};
}

void Application::makeTray() {
  SDL_Surface* const icon = drawIcon();
  tray_ = SDL_CreateTray(icon, "kapc");
  SDL_DestroySurface(icon);
  if (tray_ == nullptr) {
    return; // Then closing the window quits.
  }
  SDL_TrayMenu* const menu = SDL_CreateTrayMenu(tray_);
  SDL_TrayEntry* const open = SDL_InsertTrayEntryAt(menu, -1, "Open", SDL_TRAYENTRY_BUTTON);
  SDL_SetTrayEntryCallback(
      open,
      [](void* const context, SDL_TrayEntry*) {
        auto* const window = static_cast<Application*>(context)->main_.native();
        SDL_ShowWindow(window);
        SDL_RaiseWindow(window);
      },
      this);
  SDL_TrayEntry* const quit = SDL_InsertTrayEntryAt(menu, -1, "Quit", SDL_TRAYENTRY_BUTTON);
  SDL_SetTrayEntryCallback(
      quit,
      [](void* const context, SDL_TrayEntry*) {
        static_cast<Application*>(context)->running_ = false;
      },
      this);
}

void Application::run() {
  bool isRestless = true;
  while (running_) {
    const bool isConnected = std::ranges::any_of(
        model_.computers, [](const auto& each) { return each.stage == Stage::connected; });
    SDL_Event event;
    if (SDL_WaitEventTimeout(&event, isRestless    ? kRestless
                                     : isConnected ? kLookAfterClipboard
                                                   : kNothingToDo)) {
      do {
        handle(event);
      } while (SDL_PollEvent(&event));
    }
    const bool changed = changed_.exchange(false);
    refresh();
    isRestless = false;
    if (main_.isVisible() && (changed || main_.isRestless())) {
      main_.draw([] {}, [this] { page_.draw(model_); });
      main_.present();
      isRestless = main_.isRestless();
    }
    for (const auto& [key, session] : sessions_) {
      if (session->window().isVisible() && (changed || session->needsDrawing())) {
        session->draw();
        session->window().present();
        isRestless |= session->window().isRestless();
      }
    }
  }
}

void Application::handle(const SDL_Event& event) {
  if (event.type == SDL_EVENT_QUIT) {
    running_ = false;
    return;
  }
  if (event.type == wakeEvent_) {
    return;
  }
  SDL_Window* const window = SDL_GetWindowFromEvent(&event);
  if (window == nullptr) {
    return;
  }
  if (window == main_.native()) {
    if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
      // It goes on, so that others can still use this computer.
      tray_ == nullptr ? static_cast<void>(running_ = false)
                       : static_cast<void>(SDL_HideWindow(window));
    } else if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED) {
      node_.look();
    } else if (event.type == SDL_EVENT_DROP_FILE) {
      page_.drop(event.drop.data);
    }
    main_.handle(event);
    return;
  }
  for (const auto& [key, session] : sessions_) {
    if (session->window().native() == window) {
      if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
        node_.stopUsing(key);
      }
      session->handle(event);
      return;
    }
  }
}

void Application::refresh() {
  model_.computers = node_.computers();
  model_.settings = node_.settings();
  std::map<net::Key, video::Picture> pictures;
  std::map<net::Key, bool> released;
  std::optional<clipboard::Content> copied;
  {
    const std::lock_guard lock{mutex_};
    model_.problem = SDL_GetTicks() < problemUntil_ ? problem_ : std::string{};
    pictures = std::exchange(pictures_, {});
    released = std::exchange(released_, {});
    copied = std::exchange(copied_, std::nullopt);
  }
  updateSessions();
  for (auto& [key, picture] : pictures) {
    if (const auto session = sessions_.find(key); session != sessions_.end()) {
      session->second->show(std::move(picture));
    }
  }
  for (const auto& [key, ignored] : released) {
    if (const auto session = sessions_.find(key); session != sessions_.end()) {
      session->second->release();
    }
  }
  if (copied) {
    clipboard_.write(*copied);
  }
  lookAfterClipboard();
  if (const auto now = SDL_GetTicks(); now >= lookedAt_ + kLookAfterDesktop || lookedAt_ == 0) {
    lookedAt_ = now;
    lookAfterDesktop();
  }
}

// One window for each computer that is used.
void Application::updateSessions() {
  for (const auto& computer : model_.computers) {
    if (!computer.isUsed) {
      sessions_.erase(computer.key);
      continue;
    }
    auto& session = sessions_[computer.key];
    if (!session) {
      session = std::make_unique<SessionWindow>(node_, computer, model_.settings.sound,
                                                [this, key = computer.key] {
                                                  {
                                                    const std::lock_guard lock{mutex_};
                                                    released_[key] = true;
                                                  }
                                                  wake();
                                                });
    }
    session->update(computer);
  }
  // Someone has to see these.
  for (const auto& computer : model_.computers) {
    const bool pairs = computer.stage == Stage::showCode;
    const bool asks = computer.stage == Stage::connected && computer.theirs == Access::asked;
    if (!pairs && !asks) {
      told_.erase(computer.key);
    } else if (told_.insert(computer.key).second) {
      page_.select(computer.key);
      SDL_ShowWindow(main_.native());
      SDL_RaiseWindow(main_.native());
    }
  }
}

void Application::lookAfterClipboard() {
  if (auto content = clipboard_.changed()) {
    node_.sendCopied(std::move(*content));
  }
}

void Application::lookAfterDesktop() {
  const bool isUsed = std::ranges::any_of(model_.computers, [](const auto& computer) {
    return computer.stage == Stage::connected && computer.theirs == Access::allowed;
  });
  if (isUsed != (awake_ != nullptr)) {
    awake_ = isUsed ? std::make_unique<desktop::StayAwake>() : nullptr;
  }
  const bool needsScreen = model_.settings.virtualScreen && !desktop::hasMonitor();
  if (needsScreen != (virtualScreen_ != nullptr)) {
    virtualScreen_ = needsScreen ? std::make_unique<desktop::VirtualScreen>() : nullptr;
  }
  if (auto screens = video::screens(); screens != screens_) {
    screens_ = screens;
    node_.setScreens(std::move(screens));
  }
}

} // namespace app
