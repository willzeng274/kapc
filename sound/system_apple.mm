#include <sound/devices.hpp>
#include <sound/stream.hpp>

#include <CoreMedia/CoreMedia.h>
#include <ScreenCaptureKit/ScreenCaptureKit.h>

#include <mutex>
#include <vector>

@interface KapcSoundOutput : NSObject <SCStreamOutput>
@property(nonatomic, copy) void (^onSound)(CMSampleBufferRef);
@end

@implementation KapcSoundOutput
- (void)stream:(SCStream*)stream
    didOutputSampleBuffer:(CMSampleBufferRef)sample
                   ofType:(SCStreamOutputType)type {
  if (type == SCStreamOutputTypeAudio) {
    self.onSound(sample);
  }
}
@end

namespace sound {
namespace {

// Left and right come in two separate buffers.
void interleave(const CMSampleBufferRef sample, std::vector<float>& out) {
  struct {
    AudioBufferList list;
    AudioBuffer second;
  } buffers{};
  CMBlockBufferRef block = nullptr;
  out.clear();
  if (CMSampleBufferGetAudioBufferListWithRetainedBlockBuffer(
          sample, nullptr, &buffers.list, sizeof(buffers), nullptr, nullptr, 0, &block) != noErr) {
    return;
  }
  const auto& left = buffers.list.mBuffers[0];
  const auto& right = buffers.list.mNumberBuffers > 1 ? buffers.second : left;
  const std::span lefts{static_cast<const float*>(left.mData), left.mDataByteSize / sizeof(float)};
  const std::span rights{static_cast<const float*>(right.mData),
                         right.mDataByteSize / sizeof(float)};
  for (std::size_t at = 0; at < std::min(lefts.size(), rights.size()); ++at) {
    out.push_back(lefts[at]);
    out.push_back(rights[at]);
  }
  CFRelease(block);
}

} // namespace

namespace {

struct State {
  std::mutex mutex;
  OnSamples onSamples; // Empty once it is no longer wanted.
  std::vector<float> samples;
  SCStream* stream{};
  KapcSoundOutput* output{};

  void give(const CMSampleBufferRef sample) {
    const std::scoped_lock lock{mutex};
    if (onSamples) {
      interleave(sample, samples);
      onSamples(samples);
    }
  }
};

} // namespace

Device recordSystem(OnSamples onSamples) {
  const auto state = std::make_shared<State>();
  state->onSamples = std::move(onSamples);
  const auto start = ^(SCShareableContent* content, NSError*) {
    SCDisplay* const display = content.displays.firstObject;
    const std::scoped_lock lock{state->mutex};
    if (display == nil || !state->onSamples) {
      return;
    }
    auto* const configuration = [[SCStreamConfiguration alloc] init];
    configuration.capturesAudio = YES;
    configuration.excludesCurrentProcessAudio = YES;
    configuration.sampleRate = kRate;
    configuration.channelCount = kChannels;
    // There is no sound without a picture, so make that as cheap as possible.
    configuration.width = 2;
    configuration.height = 2;
    configuration.minimumFrameInterval = CMTimeMake(1, 1);
    state->output = [[KapcSoundOutput alloc] init];
    state->output.onSound = ^(CMSampleBufferRef sample) {
      state->give(sample);
    };
    state->stream = [[SCStream alloc]
        initWithFilter:[[SCContentFilter alloc] initWithDisplay:display excludingWindows:@[]]
         configuration:configuration
              delegate:nil];
    [state->stream addStreamOutput:state->output
                              type:SCStreamOutputTypeAudio
                sampleHandlerQueue:dispatch_queue_create("sound", DISPATCH_QUEUE_SERIAL)
                             error:nil];
    [state->stream startCaptureWithCompletionHandler:nil];
  };
  [SCShareableContent getShareableContentExcludingDesktopWindows:NO
                                             onScreenWindowsOnly:NO
                                               completionHandler:start];
  return Device{state.get(), [state](void*) {
                  const std::scoped_lock lock{state->mutex};
                  state->onSamples = nullptr;
                  [state->stream stopCaptureWithCompletionHandler:nil];
                  // The output and the state hold on to each other.
                  state->stream = nil;
                  state->output = nil;
                }};
}

} // namespace sound
