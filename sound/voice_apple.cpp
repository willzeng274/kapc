#include "driver/names.hpp"
#include "later.hpp"

#include <sound/devices.hpp>
#include <sound/stream.hpp>

#include <AudioToolbox/AudioToolbox.h>

#include <algorithm>
#include <span>

namespace sound {
namespace {

constexpr UInt32 kFrameSize = kChannels * sizeof(float);
constexpr UInt32 kBufferSize = kSamplesInPacket * sizeof(float);
// One plays while the other is filled, and one more in case that takes long.
constexpr int kBuffers = 3;

// SDL cannot find the device, because it is hidden.
class Voice {
public:
  explicit Voice(Fill fill) : fill_{std::move(fill)} {
    const AudioStreamBasicDescription format{.mSampleRate = kRate,
                                             .mFormatID = kAudioFormatLinearPCM,
                                             .mFormatFlags = kAudioFormatFlagsNativeFloatPacked,
                                             .mBytesPerPacket = kFrameSize,
                                             .mFramesPerPacket = 1,
                                             .mBytesPerFrame = kFrameSize,
                                             .mChannelsPerFrame = kChannels,
                                             .mBitsPerChannel = sizeof(float) * 8,
                                             .mReserved = 0};
    if (AudioQueueNewOutput(&format, &onEmpty, this, nullptr, nullptr, 0, &queue_) != noErr) {
      return;
    }
    const auto device = CFStringCreateWithCString(nullptr, kHiddenSpeaker, kCFStringEncodingUTF8);
    works_ = AudioQueueSetProperty(queue_, kAudioQueueProperty_CurrentDevice, &device,
                                   sizeof(device)) == noErr;
    CFRelease(device);
    for (int buffer = 0; buffer < kBuffers && works_; ++buffer) {
      AudioQueueBufferRef memory = nullptr;
      if (AudioQueueAllocateBuffer(queue_, kBufferSize, &memory) == noErr) {
        onEmpty(this, queue_, memory);
      }
    }
    works_ = works_ && AudioQueueStart(queue_, nullptr) == noErr;
  }
  ~Voice() {
    if (queue_ != nullptr) {
      AudioQueueDispose(queue_, true); // Waits for onEmpty.
    }
  }
  Voice(const Voice&) = delete;
  Voice& operator=(const Voice&) = delete;

  [[nodiscard]] bool works() const { return works_; }

private:
  static void onEmpty(void* const context, const AudioQueueRef queue,
                      const AudioQueueBufferRef buffer) {
    const std::span samples{static_cast<float*>(buffer->mAudioData), kSamplesInPacket};
    std::ranges::fill(samples, 0.0F);
    static_cast<Voice*>(context)->fill_(samples);
    buffer->mAudioDataByteSize = kBufferSize;
    AudioQueueEnqueueBuffer(queue, buffer, 0, nullptr);
  }

  Fill fill_;
  AudioQueueRef queue_{};
  bool works_{};
};

} // namespace

Device playAsMicrophone(Fill fill) {
  return later<std::span<float>>(std::move(fill), [](Fill use) -> Device {
    auto voice = std::make_shared<Voice>(use);
    return voice->works() ? Device{std::move(voice)} : play(std::move(use));
  });
}

} // namespace sound
