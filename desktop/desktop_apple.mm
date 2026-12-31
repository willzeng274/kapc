#include "solid.hpp"

#include <desktop/permission.hpp>
#include <desktop/person.hpp>
#include <desktop/pointer.hpp>
#include <desktop/power.hpp>
#include <desktop/status.hpp>
#include <desktop/virtual_screen.hpp>
#include <desktop/wifi.hpp>

#include <AVFoundation/AVFoundation.h>
#include <AppKit/AppKit.h>
#include <ApplicationServices/ApplicationServices.h>
#include <CoreWLAN/CoreWLAN.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <Network/Network.h>
#include <ServiceManagement/ServiceManagement.h>
#include <SystemConfiguration/SystemConfiguration.h>
#include <arpa/inet.h>
#include <dns_sd.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/socket.h>
#include <unistd.h>

#include <IOKit/ps/IOPSKeys.h>
#include <IOKit/ps/IOPowerSources.h>
#include <algorithm>
#include <dlfcn.h>

#include <array>
#include <atomic>
#include <chrono>
#include <limits>
#include <mutex>
#include <optional>
#include <string>

// ---- virtual screen ----

// Apple does not document these. They are looked up by name, so a macOS without
// them only loses this feature.
@interface CGVirtualDisplayDescriptor : NSObject
@property(nonatomic, strong) dispatch_queue_t queue;
@property(nonatomic, strong) NSString* name;
@property(nonatomic) unsigned int maxPixelsWide;
@property(nonatomic) unsigned int maxPixelsHigh;
@property(nonatomic) CGSize sizeInMillimeters;
@property(nonatomic) unsigned int vendorID;
@property(nonatomic) unsigned int productID;
@property(nonatomic) unsigned int serialNum;
@end

@interface CGVirtualDisplayMode : NSObject
- (instancetype)initWithWidth:(unsigned int)width
                       height:(unsigned int)height
                  refreshRate:(double)refreshRate;
@end

@interface CGVirtualDisplaySettings : NSObject
@property(nonatomic, strong) NSArray<CGVirtualDisplayMode*>* modes;
@property(nonatomic) unsigned int hiDPI;
@end

@interface CGVirtualDisplay : NSObject
- (instancetype)initWithDescriptor:(CGVirtualDisplayDescriptor*)descriptor;
- (BOOL)applySettings:(CGVirtualDisplaySettings*)settings;
@end

namespace desktop {
namespace {

// In units of the mouse, with twice as many pixels. The first is used at first.
struct Mode {
  unsigned int width;
  unsigned int height;
};
// What monitors and MacBooks have most often.
constexpr std::array kModes{Mode{1920, 1080}, Mode{2560, 1440}, Mode{1728, 1117}, Mode{1512, 982},
                            Mode{1280, 720}};
// Each point has twice as many pixels in both directions.
constexpr unsigned int kMostWide = 2 * std::ranges::max(kModes, {}, &Mode::width).width;
constexpr unsigned int kMostHigh = 2 * std::ranges::max(kModes, {}, &Mode::height).height;
constexpr double kRefreshRate = 60;               // As most monitors.
const CGSize kMillimeters = CGSizeMake(597, 336); // 27 inches

// macOS remembers the size and place of a screen by these. "KC", and numbers that
// no other virtual screen of ours has.
constexpr unsigned int kVendor = 0x4B43;
constexpr unsigned int kProduct = 1;
constexpr unsigned int kSerial = 1;

// A Mac without a monitor still has a screen, from the vendor "unkn".
constexpr std::uint32_t kNoVendor = 0x756E6B6E;

CGVirtualDisplay* makeDisplay() {
  const Class descriptorClass = NSClassFromString(@"CGVirtualDisplayDescriptor");
  const Class displayClass = NSClassFromString(@"CGVirtualDisplay");
  const Class settingsClass = NSClassFromString(@"CGVirtualDisplaySettings");
  const Class modeClass = NSClassFromString(@"CGVirtualDisplayMode");
  if (descriptorClass == Nil || displayClass == Nil || settingsClass == Nil || modeClass == Nil) {
    return nil;
  }
  CGVirtualDisplayDescriptor* const descriptor = [[descriptorClass alloc] init];
  descriptor.queue = dispatch_get_main_queue();
  descriptor.name = @"kapc";
  descriptor.maxPixelsWide = kMostWide;
  descriptor.maxPixelsHigh = kMostHigh;
  descriptor.sizeInMillimeters = kMillimeters;
  descriptor.vendorID = kVendor;
  descriptor.productID = kProduct;
  descriptor.serialNum = kSerial;

  NSMutableArray<CGVirtualDisplayMode*>* const modes = [NSMutableArray array];
  for (const auto mode : kModes) {
    [modes addObject:[[modeClass alloc] initWithWidth:mode.width
                                               height:mode.height
                                          refreshRate:kRefreshRate]];
  }
  CGVirtualDisplaySettings* const settings = [[settingsClass alloc] init];
  settings.hiDPI = 1;
  settings.modes = modes;
  CGVirtualDisplay* const display = [[displayClass alloc] initWithDescriptor:descriptor];
  return [display applySettings:settings] ? display : nil;
}

} // namespace

bool hasMonitor() {
  std::array<CGDirectDisplayID, 16> displays{};
  std::uint32_t count = 0;
  CGGetOnlineDisplayList(displays.size(), displays.data(), &count);
  return std::any_of(displays.begin(), displays.begin() + count, [](const auto display) {
    const auto vendor = CGDisplayVendorNumber(display);
    return vendor != kNoVendor && vendor != kVendor;
  });
}

struct VirtualScreen::State {
  CGVirtualDisplay* display{};
};

VirtualScreen::VirtualScreen() : state_{std::make_unique<State>()} {
  state_->display = makeDisplay();
}
VirtualScreen::~VirtualScreen() = default;
bool VirtualScreen::works() const {
  return state_->display != nil;
}

// ---- pointer ----

namespace {

// macOS hides it while someone types, until the mouse moves. It does not count moves that
// come from a program, such as those of another computer.
class HiddenPointer {
public:
  bool isHidden(const bool saysHidden, const CGPoint place) {
    const std::scoped_lock lock{mutex_};
    if (!saysHidden) {
      typedAt_.reset();
    } else if (!wasHidden_) {
      constexpr double kJustNow = 0.5; // Apps hide the pointer right after a key.
      const double sinceKey = CGEventSourceSecondsSinceLastEventType(
          kCGEventSourceStateCombinedSessionState, kCGEventKeyDown);
      typedAt_ = sinceKey < kJustNow ? std::optional{place} : std::nullopt;
    }
    wasHidden_ = saysHidden;
    return saysHidden && (!typedAt_ || CGPointEqualToPoint(*typedAt_, place));
  }

private:
  std::mutex mutex_;
  bool wasHidden_{};
  std::optional<CGPoint> typedAt_; // Where it was when typing hid it.
};

} // namespace

std::optional<PointerPlace> pointerPlace() {
  const auto event = CGEventCreate(nullptr);
  if (event == nullptr) {
    return std::nullopt;
  }
  const auto place = CGEventGetLocation(event);
  CFRelease(event);
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations" // The cursor of AppKit does not know.
  const bool saysHidden = CGCursorIsVisible() == 0;
#pragma clang diagnostic pop
  static HiddenPointer pointer;
  return PointerPlace{.x = place.x, .y = place.y, .isHidden = pointer.isHidden(saysHidden, place)};
}

std::optional<Pointer> currentPointer() {
  @autoreleasepool {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations" // There is no other way.
    NSCursor* const cursor = NSCursor.currentSystemCursor;
#pragma clang diagnostic pop
    if (cursor == nil) {
      return std::nullopt;
    }
    constexpr int kScale = 2; // As on the screens of most Macs.
    const auto size = cursor.image.size;
    Pointer pointer{.width = static_cast<int>(size.width) * kScale,
                    .height = static_cast<int>(size.height) * kScale,
                    .left = static_cast<int>(cursor.hotSpot.x) * kScale,
                    .top = static_cast<int>(cursor.hotSpot.y) * kScale,
                    .scale = kScale,
                    .pixels = {}};
    if (pointer.width <= 0 || pointer.height <= 0) {
      return std::nullopt;
    }
    const auto width = static_cast<std::size_t>(pointer.width);
    const auto height = static_cast<std::size_t>(pointer.height);
    pointer.pixels.resize(width * height);
    const auto space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    const auto context = CGBitmapContextCreate(
        pointer.pixels.data(), width, height, 8, width * sizeof(std::uint32_t), space,
        static_cast<std::uint32_t>(kCGImageAlphaPremultipliedFirst) | kCGBitmapByteOrder32Host);
    CGColorSpaceRelease(space);
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:context
                                                                               flipped:NO];
    [cursor.image drawInRect:NSMakeRect(0, 0, pointer.width, pointer.height)];
    NSGraphicsContext.currentContext = nil;
    CGContextRelease(context);
    for (auto& pixel : pointer.pixels) {
      pixel = withColours(pixel, pixel >> 24);
    }
    return pointer;
  }
}

// ---- power ----

namespace {

// Whether the whole computer is about to sleep, or does.
class SystemSleep {
public:
  SystemSleep() {
    follow(NSWorkspaceWillSleepNotification, true);
    follow(NSWorkspaceDidWakeNotification, false);
  }
  [[nodiscard]] bool isOn() const { return isOn_; }

private:
  void follow(const NSNotificationName name, const bool sleeps) {
    [NSWorkspace.sharedWorkspace.notificationCenter addObserverForName:name
                                                                object:nil
                                                                 queue:nil
                                                            usingBlock:^(NSNotification*) {
                                                              isOn_ = sleeps;
                                                            }];
  }
  std::atomic<bool> isOn_{};
};

} // namespace

void turnScreenOn() {
  // Turning the screen on would keep the computer from going to sleep.
  static const SystemSleep* const sleep = new SystemSleep; // Until the program ends.
  if (sleep->isOn() || !CGDisplayIsAsleep(CGMainDisplayID())) {
    return;
  }
  // Only a new one turns it on, so none is kept.
  IOPMAssertionID active{kIOPMNullAssertionID};
  if (IOPMAssertionDeclareUserActivity(CFSTR("Someone uses this computer from another one"),
                                       kIOPMUserActiveRemote, &active) == kIOReturnSuccess) {
    IOPMAssertionRelease(active);
  }
}

struct StayAwake::State {
  IOPMAssertionID awake{kIOPMNullAssertionID};
};

StayAwake::StayAwake(const bool withScreen) : state_{std::make_unique<State>()} {
  IOPMAssertionCreateWithName(
      withScreen ? kIOPMAssertPreventUserIdleDisplaySleep : kIOPMAssertPreventUserIdleSystemSleep,
      kIOPMAssertionLevelOn, CFSTR("Another computer uses this one, or wants to later"),
      &state_->awake);
  if (withScreen) {
    turnScreenOn();
  }
}
StayAwake::~StayAwake() {
  IOPMAssertionRelease(state_->awake);
}

// ---- permissions ----

namespace {

void openSettings(NSString* const page) {
  NSString* const address = [@"x-apple.systempreferences:com.apple.preference.security?Privacy_"
      stringByAppendingString:page];
  [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:address]];
}

// macOS has no function for this, but it refuses to look for services when someone does not allow
// the local network. It never says so while it only waits for the answer, or checks a new version.
class NetworkDenial {
public:
  NetworkDenial() {
    const auto queue = dispatch_queue_create("kapc.local-network", DISPATCH_QUEUE_SERIAL);
    nw_browser_set_queue(browser_, queue);
    nw_browser_set_state_changed_handler(
        browser_, ^(nw_browser_state_t, const nw_error_t _Nullable error) {
          isDenied_ = error != nil && nw_error_get_error_code(error) == kDNSServiceErr_PolicyDenied;
        });
    nw_browser_start(browser_);
  }
  [[nodiscard]] explicit operator bool() const { return isDenied_; }

private:
  // Nobody offers this, and the name has to be in Info.plist.
  nw_browser_t browser_{
      nw_browser_create(nw_browse_descriptor_create_bonjour_service("_kapc._udp", nullptr),
                        nw_parameters_create_secure_udp(NW_PARAMETERS_DISABLE_PROTOCOL,
                                                        NW_PARAMETERS_DEFAULT_CONFIGURATION))};
  std::atomic<bool> isDenied_{};
};

// Without the permission a packet to everyone fails with this error. That is also so for a moment
// when a new version starts.
bool mayUseNetwork(const ifaddrs& network) {
  const int descriptor = ::socket(AF_INET6, SOCK_DGRAM, 0);
  const unsigned index = if_nametoindex(network.ifa_name);
  sockaddr_in6 everyone{};
  everyone.sin6_len = sizeof(everyone);
  everyone.sin6_family = AF_INET6;
  everyone.sin6_scope_id = index;
  constexpr in_port_t kDiscard = 9; // Nobody answers there.
  everyone.sin6_port = htons(kDiscard);
  inet_pton(AF_INET6, "ff02::1", &everyone.sin6_addr);
  setsockopt(descriptor, IPPROTO_IPV6, IPV6_MULTICAST_IF, &index, sizeof(index));
  const auto sent = ::sendto(descriptor, nullptr, 0, 0,
                             reinterpret_cast<const sockaddr*>(&everyone), sizeof(everyone));
  const bool isBlocked = sent < 0 && errno == EHOSTUNREACH;
  ::close(descriptor);
  return !isBlocked;
}

// Someone can allow it later, and then a packet passes at once.
bool mayUseLocalNetwork() {
  static const NetworkDenial denial;
  if (!denial) {
    return true;
  }
  ifaddrs* all = nullptr;
  if (getifaddrs(&all) != 0) {
    return true;
  }
  constexpr unsigned kNeeded = IFF_UP | IFF_RUNNING | IFF_BROADCAST | IFF_MULTICAST;
  bool isAny = false;
  bool may = false;
  for (const auto* each = all; each != nullptr && !may; each = each->ifa_next) {
    if (each->ifa_addr != nullptr && each->ifa_addr->sa_family == AF_INET6 &&
        (each->ifa_flags & kNeeded) == kNeeded) {
      isAny = true;
      may = mayUseNetwork(*each);
    }
  }
  freeifaddrs(all);
  return may || !isAny;
}

} // namespace

namespace {

// Since macOS 27.3 someone can allow single apps only, and nothing appears if a program asks
// without saying that it means all of them. The names are looked up, because older versions
// do not have them.
bool mayUseAllApps(const bool asks) {
  NSMutableDictionary* const options = [@{
    (__bridge NSString*)kAXTrustedCheckOptionPrompt : @(asks)
  } mutableCopy];
  const auto constant = [](const char* const name) -> NSString* {
    const auto* const found = static_cast<const CFStringRef*>(dlsym(RTLD_DEFAULT, name));
    return found == nullptr ? nil : (__bridge NSString*)*found;
  };
  NSString* const which = constant("kAXTrustedCheckOptionTargetBundleIdentifier");
  NSString* const all = constant("kAXTrustedCheckTargetAllApplications");
  if (which != nil && all != nil) {
    options[which] = all;
  }
  return AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)options);
}

std::string nameOfInput() {
  if (@available(macOS 27.3, *)) {
    return "System & App Protection Override";
  }
  return "Accessibility";
}

std::string helpFor(const Need& need) {
  const auto page = "System Settings, Privacy & Security, " + need.name;
  if (@available(macOS 27.3, *)) {
    if (need.permission == Permission::useInput) {
      NSString* const own = [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleName"];
      return "In " + page + ", press +, pick " + (own == nil ? "it" : own.UTF8String) +
             " below Recently Requested, and then Override System Protections.";
    }
  }
  return "Switch it on in " + page + ".";
}

} // namespace

bool isAllowed(const Permission permission) {
  switch (permission) {
  case Permission::seeScreen:
    return CGPreflightScreenCaptureAccess();
  case Permission::useInput:
    return mayUseAllApps(false);
  case Permission::microphone:
    return [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio] ==
           AVAuthorizationStatusAuthorized;
  case Permission::localNetwork:
    return mayUseLocalNetwork();
  case Permission::administrators:
    return true;
  }
}

std::vector<Need> needs() {
  std::vector<Need> all{
      {Permission::useInput,
       {},
       nameOfInput(),
       "Lets other devices use the mouse and keyboard of this Mac",
       {}},
      {Permission::seeScreen,
       {},
       "Screen Recording",
       "Lets other devices see and hear this Mac",
       {}},
      {Permission::localNetwork, {}, "Local Network", "Lets it reach the devices around you", {}},
      {Permission::microphone, {}, "Microphone", "Lets you speak on other devices", {}}};
  for (auto& need : all) {
    need.state = isAllowed(need.permission) ? State::allowed : State::missing;
    need.help = helpFor(need);
  }
  return all;
}

bool startAsAdministrator() {
  return false;
}

void ask(const Permission permission) {
  switch (permission) {
  case Permission::seeScreen:
    if (!CGRequestScreenCaptureAccess()) {
      openSettings(@"ScreenCapture");
    }
    return;
  case Permission::useInput:
    mayUseAllApps(true); // Shows a message with a button that opens the settings.
    if (@available(macOS 27.3, *)) {
      openSettings(@"Accessibility"); // Shows nothing, and only puts the program on a list there.
    }
    return;
  case Permission::microphone:
    if ([AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio] ==
        AVAuthorizationStatusNotDetermined) {
      [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio
                               completionHandler:^(BOOL){
                               }];
    } else {
      openSettings(@"Microphone");
    }
    return;
  case Permission::localNetwork:
    // macOS asked when kapc looked for other computers.
    return openSettings(@"LocalNetwork");
  case Permission::administrators:
    return;
  }
}

void openSettings(const Permission permission) {
  switch (permission) {
  case Permission::seeScreen:
    return openSettings(@"ScreenCapture");
  case Permission::useInput:
    return openSettings(@"Accessibility");
  case Permission::microphone:
    return openSettings(@"Microphone");
  case Permission::localNetwork:
    return openSettings(@"LocalNetwork");
  case Permission::administrators:
    return;
  }
}

// The block keeps its own copy, and a reference would be gone by then.
// NOLINTNEXTLINE(performance-unnecessary-value-param)
void onActivate(std::function<void()> activate) {
  static id observer = nil;
  [NSNotificationCenter.defaultCenter removeObserver:observer];
  observer = [NSNotificationCenter.defaultCenter
      addObserverForName:NSApplicationDidBecomeActiveNotification
                  object:nil
                   queue:nil
              usingBlock:^(NSNotification*) {
                activate();
              }];
}

namespace {

constexpr NSString* kDriver = @"kapc-microphone.driver";
constexpr NSString* kDrivers = @"/Library/Audio/Plug-Ins/HAL/";

} // namespace

bool hasMicrophoneDevice() {
  return [NSFileManager.defaultManager fileExistsAtPath:[kDrivers stringByAppendingString:kDriver]];
}

bool installMicrophoneDevice() {
  NSString* const from = [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:kDriver];
  // coreaudiod only looks for drivers when it starts, and macOS starts it again.
  NSString* const script = [NSString
      stringWithFormat:@"do shell script \"mkdir -p \" & quoted form of \"%@\" & \" && cp -R \" & "
                       @"quoted form of \"%@\" & \" \" & quoted form of \"%@\" & "
                       @"\" && killall coreaudiod\" with administrator privileges",
                       kDrivers, from, kDrivers];
  NSDictionary* error = nil;
  [[[NSAppleScript alloc] initWithSource:script] executeAndReturnError:&error];
  return error == nil;
}

bool startsAtLogin() {
  return SMAppService.mainAppService.status == SMAppServiceStatusEnabled;
}

bool setStartsAtLogin(const bool starts) {
  SMAppService* const service = SMAppService.mainAppService;
  return starts ? [service registerAndReturnError:nil] : [service unregisterAndReturnError:nil];
}

// ---- status ----

namespace {

bool isLocked() {
  const NSDictionary* const session = CFBridgingRelease(CGSessionCopyCurrentDictionary());
  return [session[@"CGSSessionScreenIsLocked"] boolValue] == YES;
}

void addBattery(Status& status) {
  const auto info = IOPSCopyPowerSourcesInfo();
  if (info == nullptr) {
    return;
  }
  const NSArray* const sources = CFBridgingRelease(IOPSCopyPowerSourcesList(info));
  for (id source in sources) {
    const NSDictionary* const about =
        (__bridge NSDictionary*)IOPSGetPowerSourceDescription(info, (__bridge CFTypeRef)source);
    if ([about[@kIOPSTypeKey] isEqual:@kIOPSInternalBatteryType]) {
      status.battery = [about[@kIOPSCurrentCapacityKey] intValue];
      status.isCharging = [about[@kIOPSPowerSourceStateKey] isEqual:@kIOPSACPowerValue];
    }
  }
  CFRelease(info);
}

} // namespace

std::optional<Wifi> currentWifi() {
  @autoreleasepool {
    CWInterface* const wifi = CWWiFiClient.sharedWiFiClient.interface;
    CWChannel* const channel = wifi.wlanChannel;
    // It stays connected next to a cable, but is not used then.
    NSDictionary* const network =
        CFBridgingRelease(SCDynamicStoreCopyValue(nullptr, CFSTR("State:/Network/Global/IPv4")));
    if (channel == nil || ![network[@"PrimaryInterface"] isEqual:wifi.interfaceName]) {
      return {};
    }
    const int gigahertz = channel.channelBand == kCWChannelBand2GHz   ? 2
                          : channel.channelBand == kCWChannelBand5GHz ? 5
                                                                      : 6;
    return Wifi{.channel = static_cast<int>(channel.channelNumber),
                .gigahertz = gigahertz,
                .signal = static_cast<int>(wifi.rssiValue),
                .noise = static_cast<int>(wifi.noiseMeasurement),
                .megabits = static_cast<int>(wifi.transmitRate)};
  }
}

Status currentStatus() {
  @autoreleasepool {
    const auto version = NSProcessInfo.processInfo.operatingSystemVersion;
    Status status{.system = "macOS " + std::to_string(version.majorVersion) + "." +
                            std::to_string(version.minorVersion),
                  .isLocked = isLocked()};
    if (version.patchVersion > 0) {
      status.system += "." + std::to_string(version.patchVersion);
    }
    addBattery(status);
    return status;
  }
}

// ---- the person ----

std::optional<LastInput> lastInput() {
  const auto since = [](const std::initializer_list<CGEventType> types) {
    double least = std::numeric_limits<double>::max();
    for (const auto type : types) {
      least = std::min(
          least, CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateHIDSystemState, type));
    }
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::duration<double>{least});
  };
  LastInput result{
      .sinceMove = since({kCGEventMouseMoved, kCGEventLeftMouseDragged, kCGEventScrollWheel}),
      .sincePress = since({kCGEventLeftMouseDown, kCGEventRightMouseDown, kCGEventOtherMouseDown,
                           kCGEventKeyDown, kCGEventFlagsChanged})};
  // From front to back. The first ordinary one of the app in front has the keyboard. One of an
  // app behind it can lie above, for example while an agent uses that.
  const pid_t front = NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier;
  NSArray* const windows = CFBridgingRelease(CGWindowListCopyWindowInfo(
      kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID));
  for (NSDictionary* const each in windows) {
    if ([each[(__bridge NSString*)kCGWindowLayer] intValue] == 0 &&
        [each[(__bridge NSString*)kCGWindowOwnerPID] intValue] == front) {
      result.front = [each[(__bridge NSString*)kCGWindowNumber] unsignedIntValue];
      break;
    }
  }
  return result;
}

} // namespace desktop
