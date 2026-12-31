#include "apple.hpp"

#include <video/screen.hpp>

#include <AppKit/AppKit.h>
#include <CoreGraphics/CoreGraphics.h>
#include <ScreenCaptureKit/ScreenCaptureKit.h>

#include <mutex>

namespace video {

bool maySeeScreens() {
  return CGPreflightScreenCaptureAccess();
}

std::vector<Screen> screens() {
  std::uint32_t count = 0;
  CGGetActiveDisplayList(0, nullptr, &count);
  std::vector<CGDirectDisplayID> ids(count);
  CGGetActiveDisplayList(count, ids.data(), &count);
  ids.resize(count);
  std::vector<Screen> result;
  for (const auto id : ids) {
    const auto place = CGDisplayBounds(id);
    Screen screen{
        .id = id,
        .name = "Screen",
        .pixels = {},
        .left = static_cast<int>(place.origin.x),
        .top = static_cast<int>(place.origin.y),
        .place = {static_cast<int>(place.size.width), static_cast<int>(place.size.height)}};
    if (const auto mode = CGDisplayCopyDisplayMode(id); mode != nullptr) {
      screen.pixels = {static_cast<int>(CGDisplayModeGetPixelWidth(mode)),
                       static_cast<int>(CGDisplayModeGetPixelHeight(mode))};
      CGDisplayModeRelease(mode);
    }
    for (NSScreen* const candidate in NSScreen.screens) {
      if ([candidate.deviceDescription[@"NSScreenNumber"] unsignedIntValue] == id) {
        screen.name = candidate.localizedName.UTF8String;
      }
    }
    result.push_back(std::move(screen));
  }
  return result;
}

std::optional<Picture> pictureOfWindow(const std::uint32_t window) {
  // ScreenCaptureKit sometimes never answers.
  constexpr std::int64_t kPatience = 3 * NSEC_PER_SEC;
  struct Result {
    std::optional<Picture> picture;
    dispatch_semaphore_t isDone{dispatch_semaphore_create(0)};
  };
  const auto result = std::make_shared<Result>(); // The system can answer too late.
  const auto take = ^(SCShareableContent* content, NSError*) {
    SCWindow* found = nil;
    for (SCWindow* const each in content.windows) {
      found = each.windowID == window ? each : found;
    }
    if (found == nil) {
      dispatch_semaphore_signal(result->isDone);
      return;
    }
    auto* const filter = [[SCContentFilter alloc] initWithDesktopIndependentWindow:found];
    auto* const configuration = [[SCStreamConfiguration alloc] init];
    const auto pixels = [&](const CGFloat side) {
      return static_cast<std::size_t>(side * filter.pointPixelScale);
    };
    configuration.width = pixels(filter.contentRect.size.width);
    configuration.height = pixels(filter.contentRect.size.height);
    configuration.pixelFormat = kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange;
    configuration.colorMatrix = kCVImageBufferYCbCrMatrix_ITU_R_709_2;
    configuration.colorSpaceName = kCGColorSpaceSRGB;
    configuration.showsCursor = NO;
    configuration.ignoreShadowsSingleWindow = YES;
    [SCScreenshotManager captureSampleBufferWithFilter:filter
                                         configuration:configuration
                                     completionHandler:^(CMSampleBufferRef sample, NSError*) {
                                       const auto image =
                                           sample == nullptr ? nullptr
                                                             : CMSampleBufferGetImageBuffer(sample);
                                       if (image != nullptr) {
                                         result->picture = toPicture(image);
                                       }
                                       dispatch_semaphore_signal(result->isDone);
                                     }];
  };
  [SCShareableContent getShareableContentExcludingDesktopWindows:NO
                                             onScreenWindowsOnly:NO
                                               completionHandler:take];
  const auto end = dispatch_time(DISPATCH_TIME_NOW, kPatience);
  return dispatch_semaphore_wait(result->isDone, end) == 0 ? std::move(result->picture)
                                                           : std::nullopt;
}

// Shared with the blocks that ScreenCaptureKit calls, so it lives until the last
// of them is done.
struct Capture::State {
  std::mutex mutex;
  OnPicture onPicture; // Empty once it ended.
  SCStream* stream{};
  SCStreamConfiguration* configuration{};
  id output;
  bool withPointer{};

  void give(std::optional<Picture> picture) {
    const std::scoped_lock lock{mutex};
    if (onPicture) {
      const bool ended = !picture;
      onPicture(std::move(picture));
      if (ended) {
        onPicture = nullptr;
      }
    }
  }
};

} // namespace video

@interface KapcCaptureOutput : NSObject <SCStreamOutput, SCStreamDelegate>
@property(nonatomic, copy) void (^onPicture)(CVPixelBufferRef);
@property(nonatomic, copy) void (^onEnd)(void);
@end

@implementation KapcCaptureOutput
- (void)stream:(SCStream*)stream
    didOutputSampleBuffer:(CMSampleBufferRef)sample
                   ofType:(SCStreamOutputType)type {
  // There is no image when nothing changed.
  const auto image = CMSampleBufferGetImageBuffer(sample);
  if (type == SCStreamOutputTypeScreen && image != nullptr) {
    self.onPicture(image);
  }
}
- (void)stream:(SCStream*)stream didStopWithError:(NSError*)error {
  self.onEnd();
}
@end

namespace video {

Capture::Capture(const std::uint32_t screen, const bool withPointer, const int mostPerSecond,
                 OnPicture onPicture)
    : state_{std::make_shared<State>()} {
  state_->onPicture = std::move(onPicture);
  state_->withPointer = withPointer;
  const auto state = state_;
  const auto start = ^(SCShareableContent* content, NSError*) {
    SCDisplay* display = nil;
    for (SCDisplay* const candidate in content.displays) {
      display = candidate.displayID == screen ? candidate : display;
    }
    const auto mode = CGDisplayCopyDisplayMode(screen);
    if (display == nil || mode == nullptr) {
      CGDisplayModeRelease(mode);
      state->give(std::nullopt);
      return;
    }
    auto* const configuration = [[SCStreamConfiguration alloc] init];
    configuration.width = CGDisplayModeGetPixelWidth(mode);
    configuration.height = CGDisplayModeGetPixelHeight(mode);
    CGDisplayModeRelease(mode);
    configuration.minimumFrameInterval = CMTimeMake(1, mostPerSecond);
    configuration.pixelFormat = kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange;
    configuration.colorMatrix = kCVImageBufferYCbCrMatrix_ITU_R_709_2;
    configuration.colorSpaceName = kCGColorSpaceSRGB;

    auto* const output = [[KapcCaptureOutput alloc] init];
    output.onPicture = ^(CVPixelBufferRef image) {
      state->give(toPicture(image));
    };
    output.onEnd = ^{
      state->give(std::nullopt);
    };
    const std::scoped_lock lock{state->mutex};
    if (!state->onPicture) {
      return; // No longer wanted.
    }
    state->output = output;
    configuration.showsCursor = state->withPointer;
    state->configuration = configuration;
    state->stream = [[SCStream alloc]
        initWithFilter:[[SCContentFilter alloc] initWithDisplay:display excludingWindows:@[]]
         configuration:configuration
              delegate:output];
    [state->stream addStreamOutput:output
                              type:SCStreamOutputTypeScreen
                sampleHandlerQueue:dispatch_queue_create("capture", DISPATCH_QUEUE_SERIAL)
                             error:nil];
    [state->stream startCaptureWithCompletionHandler:^(NSError* error) {
      if (error != nil) {
        state->give(std::nullopt);
      }
    }];
  };
  [SCShareableContent getShareableContentExcludingDesktopWindows:NO
                                             onScreenWindowsOnly:NO
                                               completionHandler:start];
}

bool Capture::showPointer(const bool shows) {
  const std::scoped_lock lock{state_->mutex};
  state_->withPointer = shows; // Also if it did not start yet.
  state_->configuration.showsCursor = shows;
  [state_->stream updateConfiguration:state_->configuration completionHandler:nil];
  return true;
}

Capture::~Capture() {
  if (!state_) {
    return;
  }
  const std::scoped_lock lock{state_->mutex};
  state_->onPicture = nullptr;
  [state_->stream stopCaptureWithCompletionHandler:nil];
  // The output and the state hold on to each other.
  state_->stream = nil;
  state_->output = nil;
}
Capture::Capture(Capture&&) noexcept = default;
Capture& Capture::operator=(Capture&&) noexcept = default;

} // namespace video
