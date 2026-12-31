// A sound device for macOS. What kapc plays on it, other programs can record, so
// the microphone of another computer works like one of this Mac.

#include "loop.hpp"
#include "names.hpp"

#include <aspl/Driver.hpp>

#include <cmath>
#include <memory>
#include <string>
#include <utility>

namespace {

constexpr UInt32 kRate = 48'000; // As Opus and most devices.
constexpr UInt32 kFrameSize = sound::Loop::kChannels * sizeof(float);

// kapc writes to one device, and other programs read from another. With a single
// one macOS would ask whether kapc may use the microphone when it only plays.
class Writer final : public aspl::IORequestHandler {
public:
  explicit Writer(std::shared_ptr<sound::Loop> loop) : loop_{std::move(loop)} {}
  void OnWriteMixedOutput(const std::shared_ptr<aspl::Stream>&, Float64, Float64,
                          const void* const bytes, const UInt32 size) override {
    loop_->write({static_cast<const float*>(bytes), size / sizeof(float)});
  }

private:
  std::shared_ptr<sound::Loop> loop_;
};

class Reader final : public aspl::IORequestHandler {
public:
  explicit Reader(std::shared_ptr<sound::Loop> loop) : loop_{std::move(loop)} {}
  void OnReadClientInput(const std::shared_ptr<aspl::Client>&, const std::shared_ptr<aspl::Stream>&,
                         Float64, const Float64 time, void* const bytes,
                         const UInt32 size) override {
    loop_->read(std::llround(time), {static_cast<float*>(bytes), size / sizeof(float)});
  }

private:
  std::shared_ptr<sound::Loop> loop_;
};

aspl::StreamParameters stream(const aspl::Direction direction) {
  aspl::StreamParameters parameters;
  parameters.Direction = direction;
  parameters.Format = {.mSampleRate = kRate,
                       .mFormatID = kAudioFormatLinearPCM,
                       .mFormatFlags = kAudioFormatFlagsNativeFloatPacked,
                       .mBytesPerPacket = kFrameSize,
                       .mFramesPerPacket = 1,
                       .mBytesPerFrame = kFrameSize,
                       .mChannelsPerFrame = sound::Loop::kChannels,
                       .mBitsPerChannel = sizeof(float) * 8,
                       .mReserved = 0};
  return parameters;
}

std::shared_ptr<aspl::Device> makeDevice(const std::shared_ptr<aspl::Context>& context,
                                         const std::string& name, const std::string& id,
                                         const aspl::Direction direction) {
  aspl::DeviceParameters parameters;
  parameters.Name = name;
  parameters.Manufacturer = "kapc";
  parameters.DeviceUID = id;
  parameters.ModelUID = id;
  parameters.SampleRate = kRate;
  parameters.ChannelCount = sound::Loop::kChannels;
  auto device = std::make_shared<aspl::Device>(context, parameters);
  device->AddStreamAsync(stream(direction));
  return device;
}

std::shared_ptr<aspl::Driver> makeDriver() {
  const auto loop = std::make_shared<sound::Loop>();
  auto context = std::make_shared<aspl::Context>();
  auto microphone =
      makeDevice(context, "kapc Microphone", "kapc-microphone", aspl::Direction::Input);
  microphone->SetIOHandler(std::make_shared<Reader>(loop));
  auto speaker = makeDevice(context, "kapc", sound::kHiddenSpeaker, aspl::Direction::Output);
  speaker->SetIOHandler(std::make_shared<Writer>(loop));
  speaker->SetIsHidden(true);
  auto plugin = std::make_shared<aspl::Plugin>(context);
  plugin->AddDevice(microphone);
  plugin->AddDevice(speaker);
  return std::make_shared<aspl::Driver>(context, plugin);
}

} // namespace

// Named in Info.plist.
extern "C" __attribute__((visibility("default"))) void* kapcMakeDriver(CFAllocatorRef,
                                                                       const CFUUIDRef type) {
  if (!CFEqual(type, kAudioServerPlugInTypeUUID)) {
    return nullptr;
  }
  static const auto driver = makeDriver();
  return driver->GetReference();
}
