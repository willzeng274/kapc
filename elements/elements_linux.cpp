#include "ids.hpp"

#include <elements/elements.hpp>

#include <atspi/atspi.h>
#include <gio/gio.h>

#include <algorithm>
#include <array>
#include <utility>

#include <unistd.h>

namespace elements {
namespace {

// In milliseconds. An app that hangs should not hold us up, but may take longer at its start.
constexpr int kPatience = 1500;
constexpr int kPatienceAtStart = 3000;

// Something that GLib counts who uses it.
template <typename T> class Owned {
public:
  Owned() = default;
  explicit Owned(T* const object) : object_{object} {}
  ~Owned() {
    if (object_ != nullptr) {
      g_object_unref(object_);
    }
  }
  Owned(Owned&& other) noexcept : object_{std::exchange(other.object_, nullptr)} {}
  Owned& operator=(Owned&& other) noexcept {
    std::swap(object_, other.object_);
    return *this;
  }
  Owned(const Owned& other) : object_{other.object_} {
    if (object_ != nullptr) {
      g_object_ref(object_);
    }
  }
  Owned& operator=(const Owned&) = delete;
  [[nodiscard]] T* get() const { return object_; }
  explicit operator bool() const { return object_ != nullptr; }

private:
  T* object_{};
};

std::string take(gchar* const text) {
  std::string result{text == nullptr ? "" : text};
  g_free(text);
  if (result.size() > kLongestText) {
    auto end = kLongestText;
    while (end > 0 && (static_cast<unsigned char>(result[end]) & 0xC0) == 0x80) {
      --end; // Not in the middle of a letter.
    }
    result.resize(end);
  }
  return result;
}

// It says the same of a password field as of any other, and also what is in it.
bool isGtk4(AtspiAccessible* const element) {
  auto* const all = atspi_accessible_get_attributes(element, nullptr);
  if (all == nullptr) {
    return false;
  }
  const auto* const toolkit = static_cast<const char*>(g_hash_table_lookup(all, "toolkit"));
  const bool result = toolkit != nullptr && std::string_view{toolkit} == "GTK";
  g_hash_table_unref(all);
  return result;
}

// An element, and how everyone on the bus calls it.
struct Node {
  std::string key{};
  Owned<AtspiAccessible> element{};
  bool operator==(const Node& other) const { return key == other.key; }
  struct Hash {
    std::size_t operator()(const Node& node) const { return std::hash<std::string>{}(node.key); }
  };
};

Node toNode(Owned<AtspiAccessible> element) {
  const auto& object = element.get()->parent;
  std::string key;
  if (object.app != nullptr && object.app->bus_name != nullptr) {
    key = object.app->bus_name;
  }
  key += object.path == nullptr ? "" : object.path;
  return {.key = std::move(key), .element = std::move(element)};
}

Role toRole(const AtspiRole role) {
  constexpr std::array kRoles{std::pair{ATSPI_ROLE_FRAME, Role::window},
                              std::pair{ATSPI_ROLE_WINDOW, Role::window},
                              std::pair{ATSPI_ROLE_DIALOG, Role::window},
                              std::pair{ATSPI_ROLE_ALERT, Role::window},
                              std::pair{ATSPI_ROLE_PUSH_BUTTON, Role::button},
                              std::pair{ATSPI_ROLE_TOGGLE_BUTTON, Role::checkBox},
                              std::pair{ATSPI_ROLE_CHECK_BOX, Role::checkBox},
                              std::pair{ATSPI_ROLE_CHECK_MENU_ITEM, Role::checkBox},
                              std::pair{ATSPI_ROLE_RADIO_BUTTON, Role::radioButton},
                              std::pair{ATSPI_ROLE_ENTRY, Role::field},
                              std::pair{ATSPI_ROLE_SPIN_BUTTON, Role::field},
                              std::pair{ATSPI_ROLE_TERMINAL, Role::field},
                              std::pair{ATSPI_ROLE_PASSWORD_TEXT, Role::password},
                              std::pair{ATSPI_ROLE_TEXT, Role::field},
                              std::pair{ATSPI_ROLE_LABEL, Role::text},
                              std::pair{ATSPI_ROLE_STATIC, Role::text},
                              std::pair{ATSPI_ROLE_PARAGRAPH, Role::text},
                              std::pair{ATSPI_ROLE_HEADING, Role::heading},
                              std::pair{ATSPI_ROLE_LINK, Role::link},
                              std::pair{ATSPI_ROLE_IMAGE, Role::image},
                              std::pair{ATSPI_ROLE_ICON, Role::image},
                              std::pair{ATSPI_ROLE_LIST, Role::list},
                              std::pair{ATSPI_ROLE_LIST_BOX, Role::list},
                              std::pair{ATSPI_ROLE_TREE, Role::list},
                              std::pair{ATSPI_ROLE_LIST_ITEM, Role::row},
                              std::pair{ATSPI_ROLE_TREE_ITEM, Role::row},
                              std::pair{ATSPI_ROLE_TABLE_ROW, Role::row},
                              std::pair{ATSPI_ROLE_TABLE_CELL, Role::cell},
                              std::pair{ATSPI_ROLE_TABLE, Role::table},
                              std::pair{ATSPI_ROLE_TREE_TABLE, Role::table},
                              std::pair{ATSPI_ROLE_PAGE_TAB, Role::tab},
                              std::pair{ATSPI_ROLE_MENU_BAR, Role::menu},
                              std::pair{ATSPI_ROLE_POPUP_MENU, Role::menu},
                              std::pair{ATSPI_ROLE_MENU, Role::menuItem},
                              std::pair{ATSPI_ROLE_MENU_ITEM, Role::menuItem},
                              std::pair{ATSPI_ROLE_COMBO_BOX, Role::choice},
                              std::pair{ATSPI_ROLE_SLIDER, Role::slider},
                              std::pair{ATSPI_ROLE_TOOL_BAR, Role::toolbar},
                              std::pair{ATSPI_ROLE_DOCUMENT_WEB, Role::web},
                              std::pair{ATSPI_ROLE_DOCUMENT_FRAME, Role::web},
                              std::pair{ATSPI_ROLE_PANEL, Role::group},
                              std::pair{ATSPI_ROLE_FILLER, Role::group},
                              std::pair{ATSPI_ROLE_SECTION, Role::group},
                              std::pair{ATSPI_ROLE_SCROLL_PANE, Role::group},
                              std::pair{ATSPI_ROLE_SPLIT_PANE, Role::group},
                              std::pair{ATSPI_ROLE_PAGE_TAB_LIST, Role::group}};
  const auto* const found =
      std::ranges::find(kRoles, role, [](const auto& each) { return each.first; });
  return found == kRoles.end() ? Role::other : found->second;
}

class States {
public:
  explicit States(AtspiAccessible* const element)
      : states_{atspi_accessible_get_state_set(element)} {}
  [[nodiscard]] bool has(const AtspiStateType state) const {
    return states_ && atspi_state_set_contains(states_.get(), state) != FALSE;
  }

private:
  Owned<AtspiStateSet> states_;
};

Place placeOf(AtspiAccessible* const element) {
  const Owned component{atspi_accessible_get_component_iface(element)};
  if (!component) {
    return {};
  }
  auto* const place =
      atspi_component_get_extents(component.get(), ATSPI_COORD_TYPE_SCREEN, nullptr);
  if (place == nullptr) {
    return {};
  }
  const Place result{place->x, place->y, place->width, place->height};
  g_free(place);
  return result;
}

void check(const bool worked) {
  if (!worked) {
    throw Problem{"the app cannot do this with it, or it is not there any more"};
  }
}

class LinuxReader final : public Reader {
public:
  LinuxReader() {
    // Most programs only say what is in them once someone uses this.
    const Owned bus{g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr)};
    if (bus) {
      auto* const answer = g_dbus_connection_call_sync(
          bus.get(), "org.a11y.Bus", "/org/a11y/bus", "org.freedesktop.DBus.Properties", "Set",
          g_variant_new("(ssv)", "org.a11y.Status", "IsEnabled", g_variant_new_boolean(TRUE)),
          nullptr, G_DBUS_CALL_FLAGS_NONE, kPatience, nullptr, nullptr);
      if (answer != nullptr) {
        g_variant_unref(answer);
      }
    }
    works_ = bus && atspi_init() <= 1; // 1 if someone did it before.
    if (works_) {
      atspi_set_timeout(kPatience, kPatienceAtStart);
    }
  }

  std::vector<Window> windows() override {
    if (!works_) {
      throw Problem{"this desktop has no AT-SPI, which tells what is in windows"};
    }
    found_.clear();
    std::vector<Window> result;
    const Owned desktop{atspi_get_desktop(0)};
    each(desktop.get(), [&](const Owned<AtspiAccessible>& app) {
      const auto process = atspi_accessible_get_process_id(app.get(), nullptr);
      if (process == static_cast<guint>(getpid())) {
        return;
      }
      const auto name = take(atspi_accessible_get_name(app.get(), nullptr));
      each(app.get(), [&](Owned<AtspiAccessible> window) {
        const States states{window.get()};
        const auto place = placeOf(window.get());
        if (!states.has(ATSPI_STATE_SHOWING) || place.width <= 0) {
          return;
        }
        const auto title = take(atspi_accessible_get_name(window.get(), nullptr));
        const bool isFront = states.has(ATSPI_STATE_ACTIVE);
        auto node = toNode(std::move(window));
        // There is no number that others would know, so this makes one.
        const auto id = numbers_.try_emplace(node.key, numbers_.size() + 1).first->second;
        result.push_back({.id = id,
                          .app = name,
                          .title = title,
                          .place = place,
                          .isFront = isFront,
                          .process = process});
        found_.insert_or_assign(id, std::move(node));
      });
    });
    return result;
  }

  Tree read(const std::uint32_t window) override {
    const auto top = find(window).element;
    atspi_accessible_clear_cache(top.get());
    Tree tree;
    ids_.begin(window);
    limit_ = {};
    add(tree, top, 0, 0);
    return tree;
  }

  void act(const std::uint32_t window, const std::uint32_t element, const Act act,
           const std::string& text) override {
    static_cast<void>(find(window));
    const auto* const node = ids_.find(window, element);
    if (node == nullptr) {
      throw Problem{"it is not there any more, so read the window again"};
    }
    auto* const target = node->element.get();
    switch (act) {
    case Act::press: {
      const Owned action{atspi_accessible_get_action_iface(target)};
      if (action && atspi_action_get_n_actions(action.get(), nullptr) > 0) {
        return check(atspi_action_do_action(action.get(), 0, nullptr) != FALSE);
      }
      return select(target);
    }
    case Act::menu: {
      const Owned action{atspi_accessible_get_action_iface(target)};
      const int count = action ? atspi_action_get_n_actions(action.get(), nullptr) : 0;
      for (int at = 0; at < count; ++at) {
        const auto name = take(atspi_action_get_action_name(action.get(), at, nullptr));
        if (name.find("menu") != std::string::npos || name.find("Menu") != std::string::npos) {
          return check(atspi_action_do_action(action.get(), at, nullptr) != FALSE);
        }
      }
      return check(false);
    }
    case Act::focus: {
      const Owned component{atspi_accessible_get_component_iface(target)};
      return check(component && atspi_component_grab_focus(component.get(), nullptr) != FALSE);
    }
    case Act::show: {
      const Owned component{atspi_accessible_get_component_iface(target)};
      return check(component && atspi_component_scroll_to(component.get(), ATSPI_SCROLL_ANYWHERE,
                                                          nullptr) != FALSE);
    }
    case Act::fill: {
      const Owned field{atspi_accessible_get_editable_text_iface(target)};
      return check(field && atspi_editable_text_set_text_contents(field.get(), text.c_str(),
                                                                  nullptr) != FALSE);
    }
    }
  }

  void bringToFront(const std::uint32_t window) override {
    const Owned component{atspi_accessible_get_component_iface(find(window).element.get())};
    if (!component || atspi_component_grab_focus(component.get(), nullptr) == FALSE) {
      throw Problem{"the app does not come to the front by itself"};
    }
  }

  Field field(const std::uint32_t window, const std::uint32_t element) override {
    const auto& top = find(window);
    const auto* const node = ids_.find(window, element);
    if (node == nullptr) {
      throw Problem{"it is not there any more, so read the window again"};
    }
    auto* const target = node->element.get();
    atspi_accessible_clear_cache_single(target);
    atspi_accessible_clear_cache_single(top.element.get());
    const States states{target};
    if (states.has(ATSPI_STATE_DEFUNCT)) {
      throw Problem{"it is not there any more, so read the window again"};
    }
    Field result{.role = toRole(atspi_accessible_get_role(target, nullptr))};
    // An element stays the focused one of its window while another window has the keyboard.
    result.hasKeyboard =
        states.has(ATSPI_STATE_FOCUSED) && States{top.element.get()}.has(ATSPI_STATE_ACTIVE);
    if (const Owned text{atspi_accessible_get_text_iface(target)}) {
      if (const int count = atspi_text_get_character_count(text.get(), nullptr); count >= 0) {
        result.letters = static_cast<std::size_t>(count);
      }
    }
    return result;
  }

  std::string keyboardOwner() override {
    for (const auto& window : windows()) {
      if (window.isFront) {
        return "window " + window.title + " in " + window.app;
      }
    }
    return "nothing that says what it is";
  }

private:
  static void each(AtspiAccessible* const parent, const auto& what) {
    const int count = parent == nullptr ? 0 : atspi_accessible_get_child_count(parent, nullptr);
    for (int at = 0; at < count; ++at) {
      if (Owned child{atspi_accessible_get_child_at_index(parent, at, nullptr)}) {
        what(std::move(child));
      }
    }
  }

  // Rows and tabs often have no action of their own, but the list that they are in has.
  static void select(AtspiAccessible* const element) {
    const Owned parent{atspi_accessible_get_parent(element, nullptr)};
    const Owned list{parent ? atspi_accessible_get_selection_iface(parent.get()) : nullptr};
    const int at = atspi_accessible_get_index_in_parent(element, nullptr);
    check(list && atspi_selection_select_child(list.get(), at, nullptr) != FALSE);
  }

  const Node& find(const std::uint32_t window) {
    if (!found_.contains(window)) {
      static_cast<void>(windows());
    }
    const auto found = found_.find(window);
    if (found == found_.end()) {
      throw Problem{"there is no such window any more"};
    }
    return found->second;
  }

  void add(Tree& tree, Owned<AtspiAccessible> top, const std::uint32_t parent, const int depth) {
    if (limit_.isReached(tree.elements.size(), depth)) {
      tree.isWhole = false;
      return;
    }
    auto* const element = top.get();
    const States states{element};
    if (!states.has(ATSPI_STATE_SHOWING) && parent != 0) {
      return;
    }
    Element result{.id = ids_.add(toNode(top)),
                   .parent = parent,
                   .role = toRole(atspi_accessible_get_role(element, nullptr)),
                   .name = take(atspi_accessible_get_name(element, nullptr)),
                   .place = placeOf(element),
                   .isEnabled =
                       states.has(ATSPI_STATE_SENSITIVE) || states.has(ATSPI_STATE_ENABLED),
                   .isFocused = states.has(ATSPI_STATE_FOCUSED),
                   .isSelected = states.has(ATSPI_STATE_SELECTED) ||
                                 states.has(ATSPI_STATE_CHECKED) || states.has(ATSPI_STATE_PRESSED),
                   .canFill = states.has(ATSPI_STATE_EDITABLE)};
    if (result.id == 0) {
      return;
    }
    if (result.role != Role::password) {
      if (const Owned text{atspi_accessible_get_text_iface(element)}) {
        const int size = atspi_text_get_character_count(text.get(), nullptr);
        result.value = take(atspi_text_get_text(
            text.get(), 0, std::min(size, static_cast<int>(kLongestText)), nullptr));
      }
      if (result.role == Role::text && result.name.empty()) {
        result.name = std::exchange(result.value, {});
      } else if (result.value == result.name) {
        result.value.clear();
      } else if (!result.value.empty() && result.canFill && !states.has(ATSPI_STATE_MULTI_LINE) &&
                 isGtk4(element)) {
        result.value = "•••";
      }
    }
    const Owned action{atspi_accessible_get_action_iface(element)};
    result.canPress = result.role != Role::text && result.role != Role::group && action &&
                      atspi_action_get_n_actions(action.get(), nullptr) > 0;
    const auto id = result.id;
    tree.elements.push_back(std::move(result));
    each(element,
         [&](Owned<AtspiAccessible> child) { add(tree, std::move(child), id, depth + 1); });
  }

  bool works_{};
  std::map<std::string, std::uint32_t> numbers_;
  std::map<std::uint32_t, Node> found_;
  Ids<Node, Node::Hash> ids_;
  Limit limit_;
};

} // namespace

std::unique_ptr<Reader> Reader::make() {
  return std::make_unique<LinuxReader>();
}

} // namespace elements
