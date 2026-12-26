#include "solid.hpp"

#include <desktop/permission.hpp>
#include <desktop/pointer.hpp>
#include <desktop/power.hpp>
#include <desktop/virtual_screen.hpp>

#include <AVFoundation/AVFoundation.h>
#include <AppKit/AppKit.h>
#include <ApplicationServices/ApplicationServices.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <ServiceManagement/ServiceManagement.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>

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
constexpr std::array kModes{Mode{1920, 1080}, Mode{2560, 1440}, Mode{1728, 1117}, Mode{1512, 982},
                            Mode{1280, 720}};
constexpr unsigned int kMostWide = 2 * 2560;
constexpr unsigned int kMostHigh = 2 * 1440;
constexpr double kRefreshRate = 60;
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

// There is no function for this. A packet to everyone fails with this error, and with
// no other while there is a network.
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

bool mayUseLocalNetwork() {
  ifaddrs* all = nullptr;
  if (getifaddrs(&all) != 0) {
    return true;
  }
  constexpr unsigned kNeeded = IFF_UP | IFF_RUNNING | IFF_BROADCAST | IFF_MULTICAST;
  bool may = true;
  for (const auto* each = all; each != nullptr && may; each = each->ifa_next) {
    if (each->ifa_addr != nullptr && each->ifa_addr->sa_family == AF_INET6 &&
        (each->ifa_flags & kNeeded) == kNeeded) {
      may = mayUseNetwork(*each);
    }
  }
  freeifaddrs(all);
  return may;
}

} // namespace

bool isAllowed(const Permission permission) {
  switch (permission) {
  case Permission::seeScreen:
    return CGPreflightScreenCaptureAccess();
  case Permission::useInput:
    return AXIsProcessTrusted();
  case Permission::microphone:
    return [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio] ==
           AVAuthorizationStatusAuthorized;
  case Permission::localNetwork:
    return mayUseLocalNetwork();
  }
}

void ask(const Permission permission) {
  switch (permission) {
  case Permission::seeScreen:
    if (!CGRequestScreenCaptureAccess()) {
      openSettings(@"ScreenCapture");
    }
    return;
  case Permission::useInput:
    // This shows a message with a button that opens the settings.
    AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)
                                      @{(__bridge NSString*)kAXTrustedCheckOptionPrompt : @YES});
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
  }
}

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

} // namespace desktop
