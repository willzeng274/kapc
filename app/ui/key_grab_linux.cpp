#include "key_grab_linux.hpp"

#include <QGuiApplication>
#include <QPointer>
#include <qpa/qplatformnativeinterface.h>

#include <shortcuts_inhibit.h>

#include <cstring>

namespace ui {
namespace {

using Manager = zwp_keyboard_shortcuts_inhibit_manager_v1;

// Nothing if this desktop has none.
Manager* findManager(wl_display* const display) {
  Manager* manager{};
  // A queue of its own, so that nothing of Qt is answered here.
  auto* const queue = wl_display_create_queue(display);
  auto* const wrapped = static_cast<wl_display*>(wl_proxy_create_wrapper(display));
  wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(wrapped), queue);
  auto* const registry = wl_display_get_registry(wrapped);
  wl_proxy_wrapper_destroy(wrapped);
  constexpr wl_registry_listener kListener{
      .global =
          [](void* const found, wl_registry* const all, const std::uint32_t name,
             const char* const interface, std::uint32_t) {
            const auto& wanted = zwp_keyboard_shortcuts_inhibit_manager_v1_interface;
            if (std::strcmp(interface, wanted.name) == 0) {
              *static_cast<Manager**>(found) =
                  static_cast<Manager*>(wl_registry_bind(all, name, &wanted, 1));
            }
          },
      .global_remove = [](void*, wl_registry*, std::uint32_t) {}};
  wl_registry_add_listener(registry, &kListener, &manager);
  wl_display_roundtrip_queue(display, queue);
  wl_registry_destroy(registry);
  if (manager != nullptr) {
    wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(manager), nullptr);
  }
  wl_event_queue_destroy(queue);
  return manager;
}

} // namespace

struct KeyGrab::State {
  QPointer<QWindow> window;
  bool works{};
  Manager* manager{};
  zwp_keyboard_shortcuts_inhibitor_v1* inhibitor{};
};

KeyGrab::KeyGrab(QWindow& window) : state_{std::make_unique<State>(State{.window = &window})} {
  auto& state = *state_;
  const auto* const native = QGuiApplication::platformNativeInterface();
  if (!QGuiApplication::platformName().startsWith(QLatin1String{"wayland"})) {
    state.works = window.setKeyboardGrabEnabled(true);
    return;
  }
  auto* const integration = const_cast<QPlatformNativeInterface*>(native);
  const auto find = [&]<typename Found>(Found*& found, void* const from) {
    found = static_cast<Found*>(from);
  };
  wl_display* display{};
  wl_seat* seat{};
  wl_surface* surface{};
  find(display, integration->nativeResourceForIntegration("wl_display"));
  find(seat, integration->nativeResourceForIntegration("wl_seat"));
  find(surface, integration->nativeResourceForWindow("surface", &window));
  if (display == nullptr || seat == nullptr || surface == nullptr) {
    return;
  }
  state.manager = findManager(display);
  if (state.manager != nullptr) {
    state.inhibitor =
        zwp_keyboard_shortcuts_inhibit_manager_v1_inhibit_shortcuts(state.manager, surface, seat);
    wl_display_flush(display);
    state.works = true;
  }
}

KeyGrab::~KeyGrab() {
  if (state_->inhibitor != nullptr) {
    zwp_keyboard_shortcuts_inhibitor_v1_destroy(state_->inhibitor);
  }
  if (state_->manager != nullptr) {
    zwp_keyboard_shortcuts_inhibit_manager_v1_destroy(state_->manager);
  } else if (state_->window) {
    state_->window->setKeyboardGrabEnabled(false);
  }
}

bool KeyGrab::works() const {
  return state_->works;
}

} // namespace ui
