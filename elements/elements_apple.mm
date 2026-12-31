#include "ids.hpp"

#include <elements/elements.hpp>

#include <AppKit/AppKit.h>
#include <ApplicationServices/ApplicationServices.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <thread>
#include <utility>

#include <unistd.h>

// The number that the window server gives a window. Not in a header, but every program that
// arranges windows uses it.
extern "C" AXError numberOfWindow(AXUIElementRef element,
                                  CGWindowID* window) __asm("__AXUIElementGetWindow");

namespace elements {
namespace {

// Without that an app that hangs would hold us up for six seconds, each time.
constexpr float kPatience = 1.5F;

NSString* const kManual = @"AXManualAccessibility";
NSString* const kEnhanced = @"AXEnhancedUserInterface";

// An element of Accessibility, kept for as long as this is.
class Node {
public:
  Node() = default;
  explicit Node(const id object) : object_{object} {}
  [[nodiscard]] AXUIElementRef get() const { return (__bridge AXUIElementRef)object_; }
  bool operator==(const Node& other) const {
    return CFEqual((__bridge CFTypeRef)object_, (__bridge CFTypeRef)other.object_) != 0;
  }
  struct Hash {
    std::size_t operator()(const Node& node) const {
      return CFHash((__bridge CFTypeRef)node.object_);
    }
  };

private:
  id object_{};
};

id valueOf(const Node& node, NSString* const name) {
  CFTypeRef value = nullptr;
  AXUIElementCopyAttributeValue(node.get(), (__bridge CFStringRef)name, &value);
  return CFBridgingRelease(value);
}

bool isElement(const id object) {
  return object != nil && CFGetTypeID((__bridge CFTypeRef)object) == AXUIElementGetTypeID();
}

std::vector<Node> nodesIn(const id value) {
  std::vector<Node> result;
  if ([value isKindOfClass:NSArray.class]) {
    for (const id each in static_cast<NSArray*>(value)) {
      if (isElement(each)) {
        result.emplace_back(each);
      }
    }
  }
  return result;
}

std::string textOf(const id value) {
  NSString* text = nil;
  if ([value isKindOfClass:NSString.class]) {
    text = value;
  } else if ([value isKindOfClass:NSAttributedString.class]) {
    text = [value string];
  } else if ([value isKindOfClass:NSNumber.class]) {
    text = [value stringValue];
  } else if ([value isKindOfClass:NSURL.class]) {
    text = [value absoluteString];
  }
  if (text.length > kLongestText) {
    // Never in the middle of a letter.
    const auto end = [text rangeOfComposedCharacterSequenceAtIndex:kLongestText].location;
    text = [[text substringToIndex:end] stringByAppendingString:@"…"];
  }
  return text.length == 0 ? std::string{} : std::string{text.UTF8String};
}

bool isYes(const id value) {
  return [value isKindOfClass:NSNumber.class] && [value boolValue];
}

// False if it did not happen in time.
bool waitUntil(const std::function<bool()>& happened) {
  constexpr std::chrono::seconds kMost{1};           // Menus open and windows come in less.
  constexpr std::chrono::milliseconds kLookEvery{5}; // Costs little, and is no wait of its own.
  for (const auto end = std::chrono::steady_clock::now() + kMost; !happened();) {
    if (std::chrono::steady_clock::now() >= end) {
      return false;
    }
    std::this_thread::sleep_for(kLookEvery);
  }
  return true;
}

// An app that opens a menu also puts its window above all others, some of them only after the menu
// is closed. As long as this lives, and for a moment after, it puts the one that the person uses
// back at once. The menu stays.
class Order {
public:
  // Of the program that is used.
  explicit Order(const pid_t used) {
    const auto front = NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier;
    // Windows of our own can only be moved on the main thread.
    if (top() != front || front == getpid() || front == used) {
      return;
    }
    const Node app{CFBridgingRelease(AXUIElementCreateApplication(front))};
    if (const id window = valueOf(app, @"AXFocusedWindow"); isElement(window)) {
      end_ = std::make_shared<std::atomic<Clock::time_point>>(Clock::time_point::max());
      std::thread{[used, front, window = Node{window}, end = end_] {
        const auto start = Clock::now();
        for (auto now = start; now < end->load(); now = Clock::now()) {
          @autoreleasepool {
            // Whoever uses the other program now wants it there. While the menu opens there is no
            // time to look first.
            if (NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier == front &&
                (now - start < kOpening || top() == used)) {
              AXUIElementPerformAction(window.get(), CFSTR("AXRaise"));
            }
          }
          std::this_thread::sleep_for(kLookEvery);
        }
      }}.detach();
    }
  }
  ~Order() {
    if (end_) {
      *end_ = Clock::now() + kAfter;
    }
  }
  Order(const Order&) = delete;
  Order& operator=(const Order&) = delete;

private:
  using Clock = std::chrono::steady_clock;
  // Shorter than a screen shows one picture.
  static constexpr std::chrono::milliseconds kLookEvery{1};
  static constexpr std::chrono::milliseconds kAfter{1000};  // An app can come to the front late.
  static constexpr std::chrono::milliseconds kOpening{150}; // Until its window is on the screen.

  // The program with the first ordinary window. The pointer that shows where a program works is one
  // of ours, and right above its window.
  static pid_t top() {
    NSArray* const all = CFBridgingRelease(CGWindowListCopyWindowInfo(
        kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID));
    for (NSDictionary* const each in all) {
      const pid_t owner = [each[(__bridge NSString*)kCGWindowOwnerPID] intValue];
      if ([each[(__bridge NSString*)kCGWindowLayer] intValue] == 0 && owner != getpid()) {
        return owner;
      }
    }
    return 0;
  }

  std::shared_ptr<std::atomic<Clock::time_point>> end_;
};

std::optional<Node> menuIn(const Node& parent) {
  for (const auto& each : nodesIn(valueOf(parent, @"AXChildren"))) {
    if ([valueOf(each, @"AXRole") isEqual:@"AXMenu"] && [valueOf(each, @"AXChildren") count] != 0) {
      return each;
    }
  }
  return {};
}

// What shows the page that something is in, if it is in one.
std::optional<Node> viewOfPage(Node node) {
  std::optional<Node> view;
  for (id parent = nil; isElement(parent = valueOf(node, @"AXParent")); node = Node{parent}) {
    if ([valueOf(node, @"AXRole") isEqual:@"AXWebArea"]) { // Pages can have others in them.
      view.emplace(parent);
    }
  }
  return view;
}

Place placeOf(const id position, const id size) {
  CGPoint at{};
  CGSize extent{};
  const auto read = [](const id value, const AXValueType type, void* const to) {
    return value != nil && CFGetTypeID((__bridge CFTypeRef)value) == AXValueGetTypeID() &&
           AXValueGetValue((__bridge AXValueRef)value, type, to);
  };
  if (!read(position, kAXValueTypeCGPoint, &at) || !read(size, kAXValueTypeCGSize, &extent)) {
    return {};
  }
  return {static_cast<int>(at.x), static_cast<int>(at.y), static_cast<int>(extent.width),
          static_cast<int>(extent.height)};
}

Role toRole(NSString* const role, NSString* const subrole) {
  if ([subrole isEqual:(__bridge NSString*)kAXSecureTextFieldSubrole]) {
    return Role::password;
  }
  if ([subrole isEqual:@"AXTabButton"]) {
    return Role::tab;
  }
  static NSDictionary<NSString*, NSNumber*>* const kRoles = @{
    @"AXWindow" : @(static_cast<int>(Role::window)),
    @"AXSheet" : @(static_cast<int>(Role::window)),
    @"AXButton" : @(static_cast<int>(Role::button)),
    @"AXDisclosureTriangle" : @(static_cast<int>(Role::button)),
    @"AXCheckBox" : @(static_cast<int>(Role::checkBox)),
    @"AXRadioButton" : @(static_cast<int>(Role::radioButton)),
    @"AXTextField" : @(static_cast<int>(Role::field)),
    @"AXTextArea" : @(static_cast<int>(Role::field)),
    @"AXComboBox" : @(static_cast<int>(Role::field)),
    @"AXStaticText" : @(static_cast<int>(Role::text)),
    @"AXHeading" : @(static_cast<int>(Role::heading)),
    @"AXLink" : @(static_cast<int>(Role::link)),
    @"AXImage" : @(static_cast<int>(Role::image)),
    @"AXList" : @(static_cast<int>(Role::list)),
    @"AXOutline" : @(static_cast<int>(Role::list)),
    @"AXRow" : @(static_cast<int>(Role::row)),
    @"AXCell" : @(static_cast<int>(Role::cell)),
    @"AXTable" : @(static_cast<int>(Role::table)),
    @"AXMenu" : @(static_cast<int>(Role::menu)),
    @"AXMenuItem" : @(static_cast<int>(Role::menuItem)),
    @"AXPopUpButton" : @(static_cast<int>(Role::choice)),
    @"AXMenuButton" : @(static_cast<int>(Role::choice)),
    @"AXSlider" : @(static_cast<int>(Role::slider)),
    @"AXToolbar" : @(static_cast<int>(Role::toolbar)),
    @"AXWebArea" : @(static_cast<int>(Role::web)),
    @"AXGroup" : @(static_cast<int>(Role::group)),
    @"AXSplitGroup" : @(static_cast<int>(Role::group)),
    @"AXScrollArea" : @(static_cast<int>(Role::group)),
    @"AXTabGroup" : @(static_cast<int>(Role::group)),
  };
  NSNumber* const found = role == nil ? nil : kRoles[role];
  return found == nil ? Role::other : static_cast<Role>(found.intValue);
}

bool overlaps(const Place& one, const Place& other) {
  return one.left < other.left + other.width && other.left < one.left + one.width &&
         one.top < other.top + other.height && other.top < one.top + one.height;
}

[[noreturn]] void fail(const AXError error) {
  switch (error) {
  case kAXErrorInvalidUIElement:
    throw Problem{"it is not there any more, so read the window again"};
  case kAXErrorAPIDisabled:
    throw Problem{"macOS does not allow it yet, in Privacy & Security under Accessibility"};
  case kAXErrorCannotComplete:
    throw Problem{"the app does not answer"};
  default:
    throw Problem{"the app cannot do this with it"};
  }
}

class AppleReader final : public Reader {
public:
  AppleReader() {
    const Node all{CFBridgingRelease(AXUIElementCreateSystemWide())};
    AXUIElementSetMessagingTimeout(all.get(), kPatience); // For every element.
  }

  std::vector<Window> windows() override {
    check();
    found_.clear();
    NSRunningApplication* const front = NSWorkspace.sharedWorkspace.frontmostApplication;
    const auto shown = programsWithWindows();
    const auto now = Clock::now();
    std::erase_if(silent_, [&](const auto& each) { return each.second <= now; });
    std::vector<Program> programs;
    for (NSRunningApplication* const app in NSWorkspace.sharedWorkspace.runningApplications) {
      // Questions of the system, and panels like the one of 1Password, are from programs that are
      // not in the Dock.
      const bool isShown = app.activationPolicy == NSApplicationActivationPolicyRegular ||
                           shown.contains(app.processIdentifier);
      const bool isThis = app.processIdentifier == getpid();
      if (isShown && !isThis && !silent_.contains(app.processIdentifier)) {
        programs.push_back({.app = app, .isFront = static_cast<bool>([app isEqual:front])});
      }
    }
    // All at the same time, so that a slow one only costs its own time.
    auto* const all = programs.data();
    dispatch_apply(programs.size(), DISPATCH_APPLY_AUTO, ^(const std::size_t at) {
      @autoreleasepool {
        ask(all[at]);
      }
    });
    std::vector<Window> result;
    for (const auto& program : programs) {
      if (program.isSilent) {
        silent_[program.app.processIdentifier] = Clock::now() + kSilence;
      }
      for (const auto& [window, node] : program.windows) {
        result.push_back(window);
        found_[window.id] = {.program = program.node, .window = node, .isPrepared = false};
      }
    }
    return result;
  }

  Tree read(const std::uint32_t window) override {
    auto& found = find(window);
    if (!std::exchange(found.isPrepared, true)) {
      prepare(found.program);
    }
    Tree tree;
    ids_.begin(window);
    limit_ = {};
    // Without its size, nothing in it could be in sight.
    const auto place =
        placeOf(valueOf(found.window, @"AXPosition"), valueOf(found.window, @"AXSize"));
    if (place.width == 0) {
      fail(kAXErrorInvalidUIElement);
    }
    add(tree, found.window, 0, place, 0);
    return tree;
  }

  void act(const std::uint32_t window, const std::uint32_t element, const Act act,
           const std::string& text) override {
    const auto& found = find(window);
    const auto* const node = ids_.find(window, element);
    if (node == nullptr) {
      fail(kAXErrorInvalidUIElement);
    }
    const auto perform = [&](NSString* const action) {
      constexpr int kTries = 4;                        // An app can be busy for a moment.
      constexpr std::chrono::milliseconds kPause{100}; // It is mostly done with that by then.
      auto error = kAXErrorSuccess;
      for (int tries = 0; tries < kTries; ++tries) {
        const auto start = Clock::now();
        error = AXUIElementPerformAction(node->get(), (__bridge CFStringRef)action);
        // Some only answer once a dialog is closed that this opened. So it did work.
        const bool isWaiting = error == kAXErrorCannotComplete && isTooLong(start);
        if (error == kAXErrorSuccess || isWaiting) {
          return;
        }
        if (error != kAXErrorCannotComplete) {
          break;
        }
        std::this_thread::sleep_for(kPause);
      }
      fail(error);
    };
    const auto set = [&](NSString* const name, const id value) {
      return AXUIElementSetAttributeValue(node->get(), (__bridge CFStringRef)name,
                                          (__bridge CFTypeRef)value);
    };
    const bool isChoice = [textIn(*node, @"AXRole") isEqual:@"AXPopUpButton"];
    std::optional<Order> order;
    if (act == Act::press || act == Act::menu || isChoice) {
      pid_t used{};
      AXUIElementGetPid(found.program.get(), &used);
      order.emplace(used);
    }
    // An open menu has the keyboard, wherever the person writes. So none stays open.
    // For one in a page, Chrome opens a menu next to that. The one in the page only looks like it.
    const auto view = isChoice ? viewOfPage(*node) : std::nullopt;
    const auto openMenu = [&] { return menuIn(view.value_or(*node)); };
    const auto choose = [&](const std::optional<std::string>& wanted) {
      perform(@"AXPress");
      std::optional<Node> menu;
      std::vector<std::pair<Node, std::string>> options;
      const auto readOptions = [&] {
        options.clear();
        menu = openMenu();
        if (menu) {
          for (const auto& item : nodesIn(valueOf(*menu, @"AXChildren"))) {
            options.emplace_back(item, textOf(valueOf(item, @"AXTitle")));
          }
        }
      };
      waitUntil([&] {
        readOptions();
        return wanted ? std::ranges::find(options, *wanted,
                                          &std::pair<Node, std::string>::second) != options.end()
                      : menu.has_value();
      });
      if (!menu) {
        if (wanted) {
          throw Problem{"it is open now, but its options cannot be read"};
        }
        return; // Drawn by the app itself.
      }
      std::string all;
      for (const auto& [item, name] : options) {
        if (name == wanted) {
          const bool isPossible = isYes(valueOf(item, @"AXEnabled"));
          if (isPossible) {
            AXUIElementPerformAction(item.get(), CFSTR("AXPress"));
          }
          // It is chosen already. Otherwise the menu would blink first, for 0.4 seconds.
          AXUIElementPerformAction(menu->get(), CFSTR("AXCancel"));
          waitUntil([&] { return !openMenu(); });
          if (!isPossible) {
            throw Problem{"this option cannot be chosen now"};
          }
          return;
        }
        all += name.empty() ? "" : (all.empty() ? "" : ", ") + name;
      }
      AXUIElementPerformAction(menu->get(), CFSTR("AXCancel"));
      throw Problem{"this is a choice, so fill it with one of these: " + all};
    };
    switch (act) {
    case Act::press: {
      if (isChoice) {
        return choose({});
      }
      if (can(*node, @"AXPress")) {
        return perform(@"AXPress");
      }
      if (can(*node, @"AXOpen")) {
        return perform(@"AXOpen");
      }
      const auto role = toRole(textIn(*node, @"AXRole"), textIn(*node, @"AXSubrole"));
      if (role == Role::row || role == Role::cell) {
        if (const auto error = set(@"AXSelected", @YES); error != kAXErrorSuccess) {
          fail(error);
        }
        return;
      }
      if (prepare(found.program) && canSoon(*node, @"AXPress")) {
        return perform(@"AXPress");
      }
      fail(kAXErrorActionUnsupported);
    }
    case Act::menu:
      return perform(@"AXShowMenu");
    case Act::focus:
      bringToFront(window); // Only that gets keys.
      if (const auto error = set(@"AXFocused", @YES); error != kAXErrorSuccess) {
        fail(error);
      }
      return;
    case Act::show:
      return perform(@"AXScrollToVisible");
    case Act::fill:
      if (isChoice) {
        return choose(text);
      }
      set(@"AXFocused", @YES); // Some only listen then.
      if (const auto error = set(@"AXValue", @(text.c_str())); error != kAXErrorSuccess) {
        fail(error);
      }
      return;
    }
  }

  // Never one of our own, which AppKit only allows on its main thread. windows() leaves them out.
  void bringToFront(const std::uint32_t window) override {
    const auto& found = find(window);
    AXUIElementSetAttributeValue(found.program.get(), CFSTR("AXFrontmost"), kCFBooleanTrue);
    AXUIElementPerformAction(found.window.get(), CFSTR("AXRaise"));
  }

  Field field(const std::uint32_t window, const std::uint32_t element) override {
    static_cast<void>(find(window));
    const auto* const node = ids_.find(window, element);
    if (node == nullptr) {
      fail(kAXErrorInvalidUIElement);
    }
    NSString* const role = textIn(*node, @"AXRole");
    if (role == nil) {
      fail(kAXErrorInvalidUIElement);
    }
    Field result{.role = toRole(role, textIn(*node, @"AXSubrole"))};
    if (const auto focused = keyboard()) {
      result.hasKeyboard = *focused == *node;
    }
    if (const id count = valueOf(*node, @"AXNumberOfCharacters");
        [count isKindOfClass:NSNumber.class]) {
      result.letters = [count unsignedIntegerValue];
    } else if (NSString* const value = textIn(*node, @"AXValue"); value != nil) {
      result.letters = value.length; // Of a password, macOS gives as many dots.
    }
    return result;
  }

  std::string keyboardOwner() override {
    const auto focused = keyboard();
    if (!focused) {
      return "nothing that says what it is";
    }
    pid_t process{};
    AXUIElementGetPid(focused->get(), &process);
    std::string text{nameOf(toRole(textIn(*focused, @"AXRole"), textIn(*focused, @"AXSubrole")))};
    for (NSString* const name in @[ @"AXTitle", @"AXDescription", @"AXPlaceholderValue" ]) {
      if (const auto called = textOf(valueOf(*focused, name)); !called.empty()) {
        text += " " + called;
        break;
      }
    }
    return text + " in " +
           textOf([NSRunningApplication runningApplicationWithProcessIdentifier:process]
                      .localizedName);
  }

private:
  static NSString* textIn(const Node& node, NSString* const name) {
    const id value = valueOf(node, name);
    return [value isKindOfClass:NSString.class] ? value : nil;
  }

  // What gets the keys. A panel can have them although another app is in front.
  static std::optional<Node> keyboard() {
    const Node all{CFBridgingRelease(AXUIElementCreateSystemWide())};
    const id focused = valueOf(all, @"AXFocusedUIElement");
    return isElement(focused) ? std::optional{Node{focused}} : std::nullopt;
  }

  struct Found {
    Node program;
    Node window;
    bool isPrepared{};
  };

  using Clock = std::chrono::steady_clock;
  static constexpr std::chrono::seconds kSilence{10}; // For one that did not answer.

  static bool isTooLong(const Clock::time_point start) {
    return Clock::now() - start >= std::chrono::duration<float>{kPatience};
  }

  struct Program {
    NSRunningApplication* app{};
    bool isFront{};
    bool isSilent{};
    Node node{};
    std::vector<std::pair<Window, Node>> windows{};
  };

  static void ask(Program& program) {
    program.node =
        Node{CFBridgingRelease(AXUIElementCreateApplication(program.app.processIdentifier))};
    const auto start = Clock::now();
    const id focused = valueOf(program.node, @"AXFocusedWindow");
    if (isTooLong(start)) {
      program.isSilent = true;
      return;
    }
    for (const auto& window : nodesIn(valueOf(program.node, @"AXWindows"))) {
      CGWindowID id = 0;
      if (numberOfWindow(window.get(), &id) != kAXErrorSuccess || id == 0) {
        continue;
      }
      const bool isFront = program.isFront && isElement(focused) && Node{focused} == window;
      program.windows.emplace_back(
          Window{.id = id,
                 .app = textOf(program.app.localizedName),
                 .title = textOf(valueOf(window, @"AXTitle")),
                 .place = placeOf(valueOf(window, @"AXPosition"), valueOf(window, @"AXSize")),
                 .isFront = isFront,
                 .process = static_cast<std::uint32_t>(program.app.processIdentifier)},
          window);
    }
  }

  static std::set<pid_t> programsWithWindows() {
    std::set<pid_t> result;
    NSArray* const all = CFBridgingRelease(CGWindowListCopyWindowInfo(
        kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID));
    for (NSDictionary* const each in all) {
      result.insert([each[(__bridge NSString*)kCGWindowOwnerPID] intValue]);
    }
    return result;
  }

  static void check() {
    if (!AXIsProcessTrusted()) {
      fail(kAXErrorAPIDisabled);
    }
  }

  Found& find(const std::uint32_t window) {
    check();
    if (!found_.contains(window)) {
      static_cast<void>(windows());
    }
    const auto found = found_.find(window);
    if (found == found_.end()) {
      throw Problem{"there is no such window any more"};
    }
    return found->second;
  }

  // Programs made with Chromium only tell what is in them once someone asks for it.
  // False if it is another one.
  static bool prepare(const Node& program) {
    const auto on = (__bridge CFTypeRef) @YES;
    if (AXUIElementSetAttributeValue(program.get(), (__bridge CFStringRef)kManual, on) ==
        kAXErrorSuccess) {
      usleep(300'000); // It makes all of it only now.
      return true;
    }
    pid_t process{};
    AXUIElementGetPid(program.get(), &process);
    NSString* const name =
        [NSRunningApplication runningApplicationWithProcessIdentifier:process].bundleIdentifier;
    // Not for all, because apps then also move their windows differently.
    for (NSString* const browser in @[
           @"com.google.Chrome", @"com.microsoft.edgemac", @"com.brave.Browser", @"org.chromium"
         ]) {
      if ([name hasPrefix:browser]) {
        AXUIElementSetAttributeValue(program.get(), (__bridge CFStringRef)kEnhanced, on);
        usleep(300'000);
        return true;
      }
    }
    return false;
  }

  // Window managers switch this off for a moment whenever another app comes to the front. Chrome
  // needs two seconds after that until anything can be pressed again.
  static bool canSoon(const Node& node, NSString* const action) {
    constexpr std::chrono::seconds kMost{4};        // Twice that.
    constexpr std::chrono::milliseconds kPause{50}; // Each question makes the app work.
    for (const auto end = Clock::now() + kMost; !can(node, action);) {
      if (Clock::now() >= end) {
        return false;
      }
      std::this_thread::sleep_for(kPause);
    }
    return true;
  }

  static bool can(const Node& node, NSString* const action) {
    CFArrayRef names = nullptr;
    AXUIElementCopyActionNames(node.get(), &names);
    return [CFBridgingRelease(names) containsObject:action];
  }

  void add(Tree& tree, const Node& node, const std::uint32_t parent, const Place& sight,
           const int depth) {
    if (limit_.isReached(tree.elements.size(), depth)) {
      tree.isWhole = false;
      return;
    }
    // All at once, because each question goes to the other program and back.
    NSArray* const names = @[
      @"AXRole", @"AXSubrole", @"AXTitle", @"AXDescription", @"AXValue", @"AXPosition", @"AXSize",
      @"AXEnabled", @"AXFocused", @"AXSelected", @"AXPlaceholderValue", @"AXVisibleRows",
      @"AXVisibleChildren", @"AXChildren"
    ];
    CFArrayRef values = nullptr;
    if (AXUIElementCopyMultipleAttributeValues(node.get(), (__bridge CFArrayRef)names,
                                               AXCopyMultipleAttributeOptions{},
                                               &values) != kAXErrorSuccess) {
      return; // It went away meanwhile.
    }
    NSArray* const all = CFBridgingRelease(values);
    const auto get = [&](const NSUInteger at) -> id { return at < all.count ? all[at] : nil; };
    enum : NSUInteger {
      kRole,
      kSubrole,
      kTitle,
      kDescription,
      kValue,
      kPosition,
      kSize,
      kEnabled,
      kFocused,
      kSelected,
      kPlaceholder,
      kVisibleRows,
      kVisibleChildren,
      kChildren
    };
    Element element{.parent = parent, .place = placeOf(get(kPosition), get(kSize))};
    // Groups can have no size and still have something in them.
    if (element.place.width > 0 && element.place.height > 0 && !overlaps(element.place, sight)) {
      return;
    }
    element.id = ids_.add(node);
    if (element.id == 0) {
      return; // Some are in two places.
    }
    NSString* const role = [get(kRole) isKindOfClass:NSString.class] ? get(kRole) : nil;
    NSString* const subrole = [get(kSubrole) isKindOfClass:NSString.class] ? get(kSubrole) : nil;
    element.role = toRole(role, subrole);
    element.name = textOf(get(kTitle));
    if (element.name.empty()) {
      element.name = textOf(get(kDescription));
    }
    if (element.name.empty()) {
      element.name = textOf(get(kPlaceholder));
    }
    const bool isChecked = element.role == Role::checkBox || element.role == Role::radioButton ||
                           element.role == Role::tab;
    if (isChecked) {
      element.isSelected = isYes(get(kValue)) || isYes(get(kSelected));
    } else if (element.role != Role::password && element.role != Role::heading) { // Its level.
      element.value = textOf(get(kValue));
      element.isSelected = isYes(get(kSelected));
    }
    if (element.role == Role::text && element.name.empty()) {
      element.name = std::exchange(element.value, {});
    }
    element.isEnabled = ![get(kEnabled) isKindOfClass:NSNumber.class] || isYes(get(kEnabled));
    element.isFocused = isYes(get(kFocused));
    element.canFill = element.role == Role::field || element.role == Role::password;
    element.canPress = element.role != Role::text && element.role != Role::group &&
                       element.role != Role::window && element.role != Role::web &&
                       can(node, @"AXPress");
    const auto id = element.id;
    tree.elements.push_back(std::move(element));

    auto children = nodesIn(get(kVisibleRows));
    if (children.empty()) {
      children = nodesIn(get(kVisibleChildren));
    }
    if (children.empty()) {
      children = nodesIn(get(kChildren));
    }
    for (const auto& child : children) {
      add(tree, child, id, sight, depth + 1);
    }
  }

  std::map<std::uint32_t, Found> found_;
  Ids<Node, Node::Hash> ids_;
  Limit limit_;
  std::map<pid_t, Clock::time_point> silent_; // Until then.
};

} // namespace

std::unique_ptr<Reader> Reader::make() {
  return std::make_unique<AppleReader>();
}

} // namespace elements
