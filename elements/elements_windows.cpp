#include "ids.hpp"

#include <elements/elements.hpp>

#include <windows.h>

#include <dwmapi.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <optional>
#include <utility>

namespace elements {
namespace {

using Microsoft::WRL::ComPtr;

std::string toUtf8(const wchar_t* const text, const std::size_t size) {
  const auto wide = static_cast<int>(std::min(size, kLongestText));
  const auto needed = WideCharToMultiByte(CP_UTF8, 0, text, wide, nullptr, 0, nullptr, nullptr);
  std::string result(static_cast<std::size_t>(std::max(needed, 0)), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text, wide, result.data(), needed, nullptr, nullptr);
  return result;
}

std::wstring toWide(const std::string& text) {
  const auto size = static_cast<int>(text.size());
  std::wstring result(
      static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, text.data(), size, nullptr, 0)),
      L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), size, result.data(),
                      static_cast<int>(result.size()));
  return result;
}

// A value of the system, freed at the end.
class Variant {
public:
  Variant() { VariantInit(&value_); }
  ~Variant() { VariantClear(&value_); }
  Variant(const Variant&) = delete;
  Variant& operator=(const Variant&) = delete;
  VARIANT* fill() { return &value_; }
  [[nodiscard]] std::string text() const {
    return value_.vt == VT_BSTR && value_.bstrVal != nullptr
               ? toUtf8(value_.bstrVal, SysStringLen(value_.bstrVal))
               : std::string{};
  }
  [[nodiscard]] bool isYes() const {
    return value_.vt == VT_BOOL && value_.boolVal != VARIANT_FALSE;
  }
  [[nodiscard]] int number() const { return value_.vt == VT_I4 ? value_.lVal : 0; }

private:
  VARIANT value_{};
};

// An element, and what Windows calls it. That stays the same for as long as it exists.
struct Node {
  std::vector<int> key{};
  ComPtr<IUIAutomationElement> element{};
  bool operator==(const Node& other) const { return key == other.key; }
  struct Hash {
    std::size_t operator()(const Node& node) const {
      std::size_t hash = node.key.size();
      for (const int each : node.key) {
        hash = hash * 31 + static_cast<std::size_t>(each);
      }
      return hash;
    }
  };
};

Node toNode(ComPtr<IUIAutomationElement> element) {
  Node node{.key = {}, .element = std::move(element)};
  SAFEARRAY* parts = nullptr;
  if (SUCCEEDED(node.element->GetRuntimeId(&parts)) && parts != nullptr) {
    LONG first = 0;
    LONG last = -1;
    SafeArrayGetLBound(parts, 1, &first);
    SafeArrayGetUBound(parts, 1, &last);
    for (LONG at = first; at <= last; ++at) {
      int part = 0;
      SafeArrayGetElement(parts, &at, &part);
      node.key.push_back(part);
    }
    SafeArrayDestroy(parts);
  }
  return node;
}

Role toRole(const int type, const bool isPassword) {
  if (isPassword) {
    return Role::password;
  }
  constexpr std::array kRoles{std::pair{UIA_WindowControlTypeId, Role::window},
                              std::pair{UIA_ButtonControlTypeId, Role::button},
                              std::pair{UIA_SplitButtonControlTypeId, Role::button},
                              std::pair{UIA_CheckBoxControlTypeId, Role::checkBox},
                              std::pair{UIA_RadioButtonControlTypeId, Role::radioButton},
                              std::pair{UIA_EditControlTypeId, Role::field},
                              std::pair{UIA_DocumentControlTypeId, Role::web},
                              std::pair{UIA_TextControlTypeId, Role::text},
                              std::pair{UIA_HyperlinkControlTypeId, Role::link},
                              std::pair{UIA_ImageControlTypeId, Role::image},
                              std::pair{UIA_ListControlTypeId, Role::list},
                              std::pair{UIA_TreeControlTypeId, Role::list},
                              std::pair{UIA_ListItemControlTypeId, Role::row},
                              std::pair{UIA_TreeItemControlTypeId, Role::row},
                              std::pair{UIA_DataItemControlTypeId, Role::row},
                              std::pair{UIA_TableControlTypeId, Role::table},
                              std::pair{UIA_DataGridControlTypeId, Role::table},
                              std::pair{UIA_TabItemControlTypeId, Role::tab},
                              std::pair{UIA_MenuControlTypeId, Role::menu},
                              std::pair{UIA_MenuBarControlTypeId, Role::menu},
                              std::pair{UIA_MenuItemControlTypeId, Role::menuItem},
                              std::pair{UIA_ComboBoxControlTypeId, Role::choice},
                              std::pair{UIA_SliderControlTypeId, Role::slider},
                              std::pair{UIA_ToolBarControlTypeId, Role::toolbar},
                              std::pair{UIA_GroupControlTypeId, Role::group},
                              std::pair{UIA_PaneControlTypeId, Role::group},
                              std::pair{UIA_TabControlTypeId, Role::group}};
  const auto* const found = std::ranges::find(
      kRoles, type, [](const auto& each) { return static_cast<int>(each.first); });
  return found == kRoles.end() ? Role::other : found->second;
}

Place toPlace(const RECT& place) {
  return {static_cast<int>(place.left), static_cast<int>(place.top),
          static_cast<int>(place.right - place.left), static_cast<int>(place.bottom - place.top)};
}

std::string appOf(const HWND window) {
  DWORD process = 0;
  GetWindowThreadProcessId(window, &process);
  const auto handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process);
  if (handle == nullptr) {
    return {};
  }
  std::array<wchar_t, 32'768> path{};
  auto size = static_cast<DWORD>(path.size());
  const bool isKnown = QueryFullProcessImageNameW(handle, 0, path.data(), &size) != FALSE;
  CloseHandle(handle);
  const auto name = std::filesystem::path{isKnown ? path.data() : L""}.stem().wstring();
  return toUtf8(name.data(), name.size());
}

// Only the lower half of a handle of a window says anything, also in 64 bits.
HWND toHandle(const std::uint32_t window) {
  return reinterpret_cast<HWND>(static_cast<std::uintptr_t>(window));
}

void check(const HRESULT result) {
  if (result == static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE)) {
    throw Problem{"it is not there any more, so read the window again"};
  }
  if (result == static_cast<HRESULT>(UIA_E_ELEMENTNOTENABLED)) {
    throw Problem{"it is disabled now"};
  }
  if (result == E_ACCESSDENIED) {
    throw Problem{"that window belongs to an administrator, and kapc does not run as one"};
  }
  if (FAILED(result)) {
    throw Problem{"the app cannot do this with it"};
  }
}

class WindowsReader final : public Reader {
public:
  WindowsReader() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER,
                     IID_PPV_ARGS(&automation_));
    if (!automation_) {
      return;
    }
    // All of it with one question, because each goes to the other program and back.
    automation_->CreateCacheRequest(&wanted_);
    for (const auto property :
         {UIA_NamePropertyId, UIA_ControlTypePropertyId, UIA_BoundingRectanglePropertyId,
          UIA_IsEnabledPropertyId, UIA_HasKeyboardFocusPropertyId, UIA_IsOffscreenPropertyId,
          UIA_IsPasswordPropertyId, UIA_ValueValuePropertyId, UIA_ValueIsReadOnlyPropertyId,
          UIA_ToggleToggleStatePropertyId, UIA_SelectionItemIsSelectedPropertyId,
          UIA_IsInvokePatternAvailablePropertyId, UIA_IsTogglePatternAvailablePropertyId,
          UIA_IsSelectionItemPatternAvailablePropertyId,
          UIA_IsExpandCollapsePatternAvailablePropertyId, UIA_IsValuePatternAvailablePropertyId}) {
      wanted_->AddProperty(property);
    }
    wanted_->put_TreeScope(TreeScope_Subtree);
    ComPtr<IUIAutomationCondition> controls;
    automation_->get_ControlViewCondition(&controls);
    wanted_->put_TreeFilter(controls.Get());
  }
  ~WindowsReader() override {
    ids_ = {};
    wanted_.Reset();
    automation_.Reset();
    CoUninitialize();
  }

  std::vector<Window> windows() override {
    std::vector<Window> result;
    EnumWindows(
        [](const HWND window, const LPARAM to) -> BOOL {
          DWORD process = 0;
          GetWindowThreadProcessId(window, &process);
          if (process == GetCurrentProcessId()) {
            return TRUE;
          }
          DWORD hidden = 0; // On another desktop, or an app that sleeps.
          DwmGetWindowAttribute(window, DWMWA_CLOAKED, &hidden, sizeof(hidden));
          std::array<wchar_t, 512> title{};
          const int size = GetWindowTextW(window, title.data(), static_cast<int>(title.size()));
          RECT place{};
          if (hidden == 0 && size > 0 && IsWindowVisible(window) != FALSE &&
              GetWindowRect(window, &place) != FALSE) {
            reinterpret_cast<std::vector<Window>*>(to)->push_back(
                {.id = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(window)),
                 .app = appOf(window),
                 .title = toUtf8(title.data(), static_cast<std::size_t>(size)),
                 .place = toPlace(place),
                 .isFront = window == GetForegroundWindow(),
                 .process = static_cast<std::uint32_t>(process)});
          }
          return TRUE;
        },
        reinterpret_cast<LPARAM>(&result));
    return result;
  }

  Tree read(const std::uint32_t window) override {
    ComPtr<IUIAutomationElement> top;
    find(window);
    check(automation_->ElementFromHandleBuildCache(toHandle(window), wanted_.Get(), &top));
    Tree tree;
    ids_.begin(window);
    limit_ = {};
    if (top) {
      add(tree, std::move(top), 0, 0);
    }
    return tree;
  }

  void act(const std::uint32_t window, const std::uint32_t element, const Act act,
           const std::string& text) override {
    find(window);
    const auto* const node = ids_.find(window, element);
    if (node == nullptr) {
      check(static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE));
      return;
    }
    auto& target = *node->element.Get();
    switch (act) {
    case Act::press:
      return press(target);
    case Act::menu: {
      ComPtr<IUIAutomationElement3> newer;
      check(node->element.As(&newer));
      return check(newer->ShowContextMenu());
    }
    case Act::focus:
      return check(target.SetFocus());
    case Act::show:
      return check(pattern<IUIAutomationScrollItemPattern>(target, UIA_ScrollItemPatternId)
                       ->ScrollIntoView());
    case Act::fill: {
      const auto value = pattern<IUIAutomationValuePattern>(target, UIA_ValuePatternId);
      const auto letters = SysAllocString(toWide(text).c_str());
      const auto result = value->SetValue(letters);
      SysFreeString(letters);
      return check(result);
    }
    }
  }

  void bringToFront(const std::uint32_t window) override {
    find(window);
    ComPtr<IUIAutomationElement> top;
    check(automation_->ElementFromHandle(toHandle(window), &top));
    if (top) {
      check(top->SetFocus());
    }
  }

  Field field(const std::uint32_t window, const std::uint32_t element) override {
    find(window);
    const auto* const node = ids_.find(window, element);
    if (node == nullptr) {
      check(static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE));
      return {};
    }
    CONTROLTYPEID type{};
    check(node->element->get_CurrentControlType(&type));
    BOOL isPassword = FALSE;
    check(node->element->get_CurrentIsPassword(&isPassword));
    Field result{.role = toRole(type, isPassword != FALSE)};
    ComPtr<IUIAutomationElement> focused;
    BOOL isSame = FALSE;
    if (SUCCEEDED(automation_->GetFocusedElement(&focused)) && focused) {
      automation_->CompareElements(focused.Get(), node->element.Get(), &isSame);
    }
    result.hasKeyboard = isSame != FALSE;
    if (const auto value =
            tryPattern<IUIAutomationValuePattern>(*node->element.Get(), UIA_ValuePatternId);
        value && isPassword == FALSE) { // Windows never says anything about a password.
      BSTR text = nullptr;
      if (SUCCEEDED(value->get_CurrentValue(&text)) && text != nullptr) {
        result.letters = SysStringLen(text);
        SysFreeString(text);
      }
    }
    return result;
  }

  std::string keyboardOwner() override {
    ComPtr<IUIAutomationElement> focused;
    if (!automation_ || FAILED(automation_->GetFocusedElement(&focused)) || !focused) {
      return "nothing that says what it is";
    }
    CONTROLTYPEID type{};
    BOOL isPassword = FALSE;
    BSTR name = nullptr;
    focused->get_CurrentControlType(&type);
    focused->get_CurrentIsPassword(&isPassword);
    std::string text{nameOf(toRole(type, isPassword != FALSE))};
    if (SUCCEEDED(focused->get_CurrentName(&name)) && name != nullptr) {
      text += " " + toUtf8(name, SysStringLen(name));
      SysFreeString(name);
    }
    return text + " in " + appOf(GetForegroundWindow());
  }

private:
  void find(const std::uint32_t window) const {
    if (!automation_) {
      throw Problem{"UI Automation does not work on this computer"};
    }
    if (IsWindow(toHandle(window)) == FALSE) {
      throw Problem{"there is no such window any more"};
    }
  }

  template <typename Pattern>
  static ComPtr<Pattern> tryPattern(IUIAutomationElement& element, const PATTERNID id) {
    ComPtr<Pattern> result;
    element.GetCurrentPatternAs(id, IID_PPV_ARGS(&result));
    return result;
  }
  template <typename Pattern>
  static ComPtr<Pattern> pattern(IUIAutomationElement& element, const PATTERNID id) {
    auto result = tryPattern<Pattern>(element, id);
    if (!result) {
      check(E_FAIL);
    }
    return result;
  }

  // Whatever a click would do. Which of these an element has depends on what it is.
  static void press(IUIAutomationElement& element) {
    if (const auto invoke = tryPattern<IUIAutomationInvokePattern>(element, UIA_InvokePatternId)) {
      return check(invoke->Invoke());
    }
    if (const auto toggle = tryPattern<IUIAutomationTogglePattern>(element, UIA_TogglePatternId)) {
      return check(toggle->Toggle());
    }
    if (const auto item =
            tryPattern<IUIAutomationSelectionItemPattern>(element, UIA_SelectionItemPatternId)) {
      return check(item->Select());
    }
    const auto expand =
        pattern<IUIAutomationExpandCollapsePattern>(element, UIA_ExpandCollapsePatternId);
    ExpandCollapseState state{};
    check(expand->get_CurrentExpandCollapseState(&state));
    check(state == ExpandCollapseState_Expanded ? expand->Collapse() : expand->Expand());
  }

  void add(Tree& tree, ComPtr<IUIAutomationElement> top, const std::uint32_t parent,
           const int depth) {
    if (limit_.isReached(tree.elements.size(), depth)) {
      tree.isWhole = false;
      return;
    }
    const auto element = std::move(top);
    const auto get = [&](const PROPERTYID property, Variant& to) {
      element->GetCachedPropertyValue(property, to.fill());
    };
    const auto isYes = [&](const PROPERTYID property) {
      Variant value;
      get(property, value);
      return value.isYes();
    };
    const auto textOf = [&](const PROPERTYID property) {
      Variant value;
      get(property, value);
      return value.text();
    };
    if (isYes(UIA_IsOffscreenPropertyId) && parent != 0) {
      return;
    }
    Element result{.id = ids_.add(toNode(element)), .parent = parent};
    if (result.id == 0) {
      return;
    }
    Variant type;
    get(UIA_ControlTypePropertyId, type);
    result.role = toRole(type.number(), isYes(UIA_IsPasswordPropertyId));
    result.name = textOf(UIA_NamePropertyId);
    if (result.role != Role::password) {
      result.value = textOf(UIA_ValueValuePropertyId);
    }
    RECT place{};
    element->get_CachedBoundingRectangle(&place);
    result.place = toPlace(place);
    result.isEnabled = isYes(UIA_IsEnabledPropertyId);
    result.isFocused = isYes(UIA_HasKeyboardFocusPropertyId);
    Variant toggled;
    get(UIA_ToggleToggleStatePropertyId, toggled);
    result.isSelected =
        isYes(UIA_SelectionItemIsSelectedPropertyId) ||
        (isYes(UIA_IsTogglePatternAvailablePropertyId) && toggled.number() == ToggleState_On);
    result.canPress = isYes(UIA_IsInvokePatternAvailablePropertyId) ||
                      isYes(UIA_IsTogglePatternAvailablePropertyId) ||
                      isYes(UIA_IsSelectionItemPatternAvailablePropertyId) ||
                      isYes(UIA_IsExpandCollapsePatternAvailablePropertyId);
    result.canFill =
        isYes(UIA_IsValuePatternAvailablePropertyId) && !isYes(UIA_ValueIsReadOnlyPropertyId);
    const auto id = result.id;
    tree.elements.push_back(std::move(result));

    ComPtr<IUIAutomationElementArray> children;
    int count = 0;
    if (SUCCEEDED(element->GetCachedChildren(&children)) && children) {
      children->get_Length(&count);
    }
    for (int at = 0; at < count; ++at) {
      ComPtr<IUIAutomationElement> child;
      if (SUCCEEDED(children->GetElement(at, &child)) && child) {
        add(tree, std::move(child), id, depth + 1);
      }
    }
  }

  ComPtr<IUIAutomation> automation_;
  ComPtr<IUIAutomationCacheRequest> wanted_;
  Ids<Node, Node::Hash> ids_;
  Limit limit_;
};

} // namespace

std::unique_ptr<Reader> Reader::make() {
  return std::make_unique<WindowsReader>();
}

} // namespace elements
