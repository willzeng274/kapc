#include "accessibility.hpp"

#include <imgui_internal.h>

#include <string_view>
#include <utility>

#ifdef KAPC_ACCESSKIT
#ifdef __APPLE__
#define ACCESSKIT_MACOS
#endif
#include <accesskit.h>
#endif

namespace app {
namespace {

// ImGui numbers its items with 32 bits, so these are free.
constexpr std::uint64_t kWindow = std::uint64_t{1} << 40;
constexpr std::uint64_t kTexts = std::uint64_t{1} << 41;

Accessibility* of(const ImGuiContext* const context) {
  return context == nullptr ? nullptr : static_cast<Accessibility*>(context->TestEngine);
}

} // namespace
} // namespace app

// ImGui calls these with IMGUI_ENABLE_TEST_ENGINE.

void ImGuiTestEngineHook_ItemAdd(ImGuiContext* const context, const ImGuiID id, const ImRect& box,
                                 const ImGuiLastItemData*) {
  if (auto* const accessibility = app::of(context)) {
    accessibility->add(id, {box.Min.x, box.Min.y, box.Max.x, box.Max.y});
  }
}

void ImGuiTestEngineHook_ItemInfo(ImGuiContext* const context, const ImGuiID id,
                                  const char* const label, const ImGuiItemStatusFlags flags) {
  using Kind = app::Accessibility::Item::Kind;
  // Its own windows, of which there are several in one of the system, are no buttons.
  const auto* const window = context->CurrentWindow;
  const bool isWindow = window != nullptr && (id == window->ID || id == window->MoveId);
  auto* const accessibility = app::of(context);
  if (accessibility != nullptr && id != 0 && !isWindow) {
    const auto kind = (flags & ImGuiItemStatusFlags_Checkable) != 0   ? Kind::checkbox
                      : (flags & ImGuiItemStatusFlags_Inputable) != 0 ? Kind::field
                                                                      : Kind::button;
    accessibility->describe(id, label, kind, (flags & ImGuiItemStatusFlags_Checked) != 0);
  }
}

void ImGuiTestEngineHook_Log(ImGuiContext*, const char*, ...) {}
const char* ImGuiTestEngine_FindItemDebugLabel(ImGuiContext*, ImGuiID) {
  return nullptr;
}

namespace app {

bool Accessibility::Item::operator==(const Item& other) const {
  return id == other.id && box.x == other.box.x && box.y == other.box.y && box.z == other.box.z &&
         box.w == other.box.w && name == other.name && value == other.value && kind == other.kind &&
         checked == other.checked;
}

void Accessibility::add(const std::uint64_t, const ImVec4& box) {
  lastBox_ = box;
}

void Accessibility::describe(const std::uint64_t id, const char* const label, const Item::Kind kind,
                             const bool checked) {
  // What follows ## is only there to tell items apart.
  std::string_view text{label == nullptr ? "" : label};
  text = text.substr(0, text.find("##"));
  items_.push_back({.id = id,
                    .box = lastBox_,
                    .name = std::string{text},
                    .value = {},
                    .kind = kind,
                    .checked = checked});
}

void Accessibility::name(const std::string& text) {
  auto* const accessibility = of(ImGui::GetCurrentContext());
  if (accessibility == nullptr) {
    return;
  }
  auto& items = accessibility->items_;
  if (const auto id = ImGui::GetItemID(); id != 0) {
    if (!items.empty() && items.back().id == id) {
      items.back().name = text;
    }
    return;
  }
  items.push_back({.id = kTexts + accessibility->texts_++,
                   .box = {ImGui::GetItemRectMin().x, ImGui::GetItemRectMin().y,
                           ImGui::GetItemRectMax().x, ImGui::GetItemRectMax().y},
                   .name = text,
                   .value = {},
                   .kind = Item::Kind::text});
}

void Accessibility::value(const std::string& text) {
  auto* const accessibility = of(ImGui::GetCurrentContext());
  if (accessibility != nullptr && !accessibility->items_.empty()) {
    accessibility->items_.back().value = text;
  }
}

#ifdef KAPC_ACCESSKIT

struct Accessibility::Adapter {
#if defined(__APPLE__)
  using Native = accesskit_macos_subclassing_adapter;
#elif defined(_WIN32)
  using Native = accesskit_windows_subclassing_adapter;
#else
  using Native = accesskit_unix_adapter;
#endif
  Accessibility& owner;
  SDL_WindowID window;
  Native* native{};

  static Uint32 eventType() {
    static const Uint32 type = SDL_RegisterEvents(1);
    return type;
  }

  // Makes the window draw another frame. From any thread.
  void wake() const {
    SDL_Event event{};
    event.type = eventType();
    event.user.windowID = window;
    SDL_PushEvent(&event);
  }

  // Everything follows with the next frame.
  static accesskit_tree_update* onActivate(void* const context) {
    auto& adapter = *static_cast<Adapter*>(context);
    adapter.owner.told_.clear();
    adapter.wake();
    return adapter.update();
  }
#if !defined(__APPLE__) && !defined(_WIN32)
  static void onDeactivate(void*) {}
#endif

  static void onAction(accesskit_action_request* const request, void* const context) {
    auto& adapter = *static_cast<Adapter*>(context);
    // Pressing a field lets the user write into it.
    if (request->action == ACCESSKIT_ACTION_CLICK || request->action == ACCESSKIT_ACTION_FOCUS) {
      const std::lock_guard lock{adapter.owner.mutex_};
      adapter.owner.pressed_.push_back(static_cast<ImGuiID>(request->target_node));
    }
    accesskit_action_request_free(request);
    adapter.wake();
  }

  accesskit_tree_update* update() const {
    auto* const update =
        accesskit_tree_update_with_capacity_and_focus(owner.items_.size() + 1, kWindow);
    auto* const root = accesskit_node_new(ACCESSKIT_ROLE_WINDOW);
    for (const auto& item : owner.items_) {
      using Kind = Item::Kind;
      const auto role = item.kind == Kind::text       ? ACCESSKIT_ROLE_LABEL
                        : item.kind == Kind::checkbox ? ACCESSKIT_ROLE_CHECK_BOX
                        : item.kind == Kind::field    ? ACCESSKIT_ROLE_TEXT_INPUT
                                                      : ACCESSKIT_ROLE_BUTTON;
      auto* const node = accesskit_node_new(role);
      const double density = SDL_GetWindowPixelDensity(SDL_GetWindowFromID(window));
      accesskit_node_set_bounds(node, {item.box.x * density, item.box.y * density,
                                       item.box.z * density, item.box.w * density});
      if (item.kind == Kind::text) {
        accesskit_node_set_value(node, item.name.c_str());
      } else {
        accesskit_node_set_label(node, item.name.c_str());
        accesskit_node_add_action(node, ACCESSKIT_ACTION_CLICK);
      }
      if (item.kind == Kind::checkbox) {
        accesskit_node_set_toggled(node,
                                   item.checked ? ACCESSKIT_TOGGLED_TRUE : ACCESSKIT_TOGGLED_FALSE);
      }
      if (item.kind == Kind::field) {
        accesskit_node_set_value(node, item.value.c_str());
        accesskit_node_add_action(node, ACCESSKIT_ACTION_FOCUS);
      }
      accesskit_node_push_child(root, item.id);
      accesskit_tree_update_push_node(update, item.id, node);
    }
    accesskit_tree_update_push_node(update, kWindow, root);
    accesskit_tree_update_set_tree_info(update, accesskit_tree_info_new(kWindow));
    return update;
  }

  static accesskit_tree_update* onUpdate(void* const context) {
    return static_cast<const Adapter*>(context)->update();
  }
};

Accessibility::Accessibility(SDL_Window* const window, ImGuiContext* const context)
    : context_{context}, adapter_{new Adapter{*this, SDL_GetWindowID(window)}} {
  context_->TestEngine = this;
  context_->TestEngineHookItems = true;
  [[maybe_unused]] const auto properties = SDL_GetWindowProperties(window);
  auto* const adapter = adapter_.get();
#if defined(__APPLE__)
  // SDL gives the keyboard to the window instead of what is in it.
  static std::once_flag once;
  std::call_once(once, [] { accesskit_macos_add_focus_forwarder_to_window_class("SDL3Window"); });
  adapter->native = accesskit_macos_subclassing_adapter_for_window(
      SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr),
      &Adapter::onActivate, adapter, &Adapter::onAction, adapter);
#elif defined(_WIN32)
  adapter->native = accesskit_windows_subclassing_adapter_new(
      static_cast<HWND>(
          SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr)),
      &Adapter::onActivate, adapter, &Adapter::onAction, adapter);
#else
  adapter->native = accesskit_unix_adapter_new(&Adapter::onActivate, adapter, &Adapter::onAction,
                                               adapter, &Adapter::onDeactivate, adapter);
#endif
}

Accessibility::~Accessibility() {
  context_->TestEngine = nullptr;
  context_->TestEngineHookItems = false;
#if defined(__APPLE__)
  accesskit_macos_subclassing_adapter_free(adapter_->native);
#elif defined(_WIN32)
  accesskit_windows_subclassing_adapter_free(adapter_->native);
#else
  accesskit_unix_adapter_free(adapter_->native);
#endif
}

void Accessibility::end() {
  if (items_ == told_) {
    return;
  }
  auto* const adapter = adapter_.get();
#if defined(__APPLE__)
  if (auto* const events = accesskit_macos_subclassing_adapter_update_if_active(
          adapter->native, &Adapter::onUpdate, adapter)) {
    accesskit_macos_queued_events_raise(events);
  }
#elif defined(_WIN32)
  if (auto* const events = accesskit_windows_subclassing_adapter_update_if_active(
          adapter->native, &Adapter::onUpdate, adapter)) {
    accesskit_windows_queued_events_raise(events);
  }
#else
  accesskit_unix_adapter_update_if_active(adapter->native, &Adapter::onUpdate, adapter);
#endif
  told_ = items_;
}

#else

struct Accessibility::Adapter {};
Accessibility::Accessibility(SDL_Window*, ImGuiContext* const context) : context_{context} {}
Accessibility::~Accessibility() = default;
void Accessibility::end() {}

#endif

void Accessibility::begin() {
  items_.clear();
  texts_ = 0;
  const std::lock_guard lock{mutex_};
  if (!pressed_.empty()) {
    ImGui::ActivateItemByID(pressed_.front()); // ImGui takes one for each frame.
    pressed_.erase(pressed_.begin());
  }
}

} // namespace app
