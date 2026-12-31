#include "apple.hpp"

#include <video/codec.hpp>

#include <VideoToolbox/VideoToolbox.h>

#include <algorithm>
#include <array>
#include <chrono>

namespace video {
namespace {

using namespace std::chrono_literals;
using Bytes = std::vector<std::byte>;
using ByteView = std::span<const std::byte>;

// VideoToolbox puts the size in front of each unit, as four big-endian bytes.
// Everyone else puts a start code in front.
constexpr std::size_t kSizeBytes = 4;
constexpr std::array kStartCode{std::byte{0}, std::byte{0}, std::byte{1}};

// The units that describe the video (H.264 table 7-1, H.265 table 7-1).
bool isDescription(const Codec codec, const ByteView unit) {
  const auto first = std::to_integer<unsigned>(unit.front());
  if (codec == Codec::h264) {
    const auto type = first & 0x1F;
    return type == 7 || type == 8; // SPS, PPS
  }
  const auto type = first >> 1 & 0x3F;
  return type >= 32 && type <= 34; // VPS, SPS, PPS
}

std::vector<ByteView> splitUnits(const ByteView frame) {
  std::vector<ByteView> units;
  auto at = std::ranges::search(frame, kStartCode);
  while (!at.empty()) {
    const auto start = at.end();
    at = std::ranges::search(start, frame.end(), kStartCode.begin(), kStartCode.end());
    // A start code may have more zeros in front. A unit never ends with one.
    auto end = at.begin();
    while (end != start && *(end - 1) == std::byte{0}) {
      --end;
    }
    if (end != start) {
      units.emplace_back(start, end);
    }
  }
  return units;
}

void addUnit(Bytes& frame, const ByteView unit) {
  frame.insert(frame.end(), kStartCode.begin(), kStartCode.end());
  frame.insert(frame.end(), unit.begin(), unit.end());
}

OSStatus readDescription(const Codec codec, const CMFormatDescriptionRef format,
                         const std::size_t index, const std::uint8_t** const unit,
                         std::size_t* const size, std::size_t* const count) {
  return codec == Codec::h264
             ? CMVideoFormatDescriptionGetH264ParameterSetAtIndex(format, index, unit, size, count,
                                                                  nullptr)
             : CMVideoFormatDescriptionGetHEVCParameterSetAtIndex(format, index, unit, size, count,
                                                                  nullptr);
}

bool isWhole(const CMSampleBufferRef sample) {
  const auto all = CMSampleBufferGetSampleAttachmentsArray(sample, false);
  if (all == nullptr || CFArrayGetCount(all) == 0) {
    return true;
  }
  const auto first = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(all, 0));
  return !CFDictionaryContainsKey(first, kCMSampleAttachmentKey_NotSync);
}

std::optional<Frame> toFrame(const Codec codec, const CMSampleBufferRef sample) {
  Frame frame{.codec = codec, .whole = isWhole(sample), .bytes = {}};
  if (frame.whole) {
    const auto format = CMSampleBufferGetFormatDescription(sample);
    std::size_t count = 1;
    for (std::size_t index = 0; index < count; ++index) {
      const std::uint8_t* unit{};
      std::size_t size{};
      if (readDescription(codec, format, index, &unit, &size, &count) != noErr) {
        return std::nullopt;
      }
      addUnit(frame.bytes, std::as_bytes(std::span{unit, size}));
    }
  }
  const auto block = CMSampleBufferGetDataBuffer(sample);
  Bytes data(CMBlockBufferGetDataLength(block));
  if (CMBlockBufferCopyDataBytes(block, 0, data.size(), data.data()) != noErr) {
    return std::nullopt;
  }
  frame.bytes.reserve(frame.bytes.size() + data.size());
  ByteView rest{data};
  while (rest.size() >= kSizeBytes) {
    std::uint32_t size{};
    std::memcpy(&size, rest.data(), sizeof(size));
    size = CFSwapInt32BigToHost(size);
    rest = rest.subspan(kSizeBytes);
    if (size > rest.size()) {
      return std::nullopt;
    }
    addUnit(frame.bytes, rest.first(size));
    rest = rest.subspan(size);
  }
  return frame;
}

// The encoder may use a second's worth at once, for example for a whole frame.
constexpr double kLimitSeconds = 1;

void set(const VTSessionRef session, const CFStringRef key, NSObject* const value) {
  // Older systems do not know every key, and work without them.
  VTSessionSetProperty(session, key, (__bridge CFTypeRef)value);
}

} // namespace

// ---- encoding ----

struct Encoder::State {
  Codec codec{};
  Owned<VTCompressionSessionRef> session;
  double bytesPerSecond{};
  std::chrono::microseconds longest{}; // What one picture may take at most.
  std::chrono::steady_clock::time_point before;
  std::chrono::microseconds time{};
  std::optional<Frame> frame;

  ~State() {
    if (session) {
      VTCompressionSessionInvalidate(session.get());
    }
  }

  static void onFrame(void* const context, void*, const OSStatus status,
                      const VTEncodeInfoFlags flags, const CMSampleBufferRef sample) {
    auto& state = *static_cast<State*>(context);
    if ((flags & kVTEncodeInfo_FrameDropped) != 0) {
      state.frame = Frame{};
    } else if (status == noErr && sample != nullptr) {
      state.frame = toFrame(state.codec, sample);
    }
  }
};

Encoder::Encoder(std::unique_ptr<State> state) : state_{std::move(state)} {}
Encoder::~Encoder() = default;
Encoder::Encoder(Encoder&&) noexcept = default;
Encoder& Encoder::operator=(Encoder&&) noexcept = default;

std::optional<Encoder> Encoder::make(const Codec codec, const Size size, const Pace pace) {
  auto state = std::make_unique<State>();
  state->codec = codec;
  state->longest = std::chrono::microseconds{1s} / pace.least;
  if (VTCompressionSessionCreate(
          nullptr, size.width, size.height,
          codec == Codec::h264 ? kCMVideoCodecType_H264 : kCMVideoCodecType_HEVC, nullptr, nullptr,
          nullptr, &State::onFrame, state.get(), state->session.out()) != noErr) {
    return std::nullopt;
  }
  const auto session = state->session.get();
  // There is also a mode for low latency. It makes smaller frames, but takes
  // twice as long for a 4K one, which is too slow for 60 of them a second.
  set(session, kVTCompressionPropertyKey_RealTime, @YES);
  set(session, kVTCompressionPropertyKey_AllowFrameReordering, @NO);
  set(session, kVTCompressionPropertyKey_ExpectedFrameRate, @(pace.most));
  // Whole frames only when asked for.
  set(session, kVTCompressionPropertyKey_MaxKeyFrameInterval, @(INT32_MAX));
  set(session, kVTCompressionPropertyKey_ColorPrimaries,
      (__bridge NSString*)kCVImageBufferColorPrimaries_ITU_R_709_2);
  set(session, kVTCompressionPropertyKey_TransferFunction,
      (__bridge NSString*)kCVImageBufferTransferFunction_ITU_R_709_2);
  set(session, kVTCompressionPropertyKey_YCbCrMatrix,
      (__bridge NSString*)kCVImageBufferYCbCrMatrix_ITU_R_709_2);
  return Encoder{std::move(state)};
}

std::optional<Frame> Encoder::encode(const Picture& picture, const double bytesPerSecond,
                                     const bool whole) {
  auto& state = *state_;
  const auto session = state.session.get();
  if (state.bytesPerSecond != bytesPerSecond) {
    state.bytesPerSecond = bytesPerSecond;
    set(session, kVTCompressionPropertyKey_AverageBitRate, @(std::llround(bytesPerSecond * 8)));
    // The average alone is only a wish.
    set(session, kVTCompressionPropertyKey_DataRateLimits,
        @[ @(std::llround(bytesPerSecond * kLimitSeconds)), @(kLimitSeconds) ]);
  }
  NSDictionary* options = @{(__bridge NSString*)kVTEncodeFrameOptionKey_ForceKeyFrame : @(whole)};
  // An encoder that expects the next picture sooner than it comes saves most of the rate for
  // pictures that never come, so it has to know the real time.
  const auto now = std::chrono::steady_clock::now();
  const auto since =
      std::chrono::duration_cast<std::chrono::microseconds>(now - std::exchange(state.before, now));
  state.time += std::clamp(since, 1us, state.longest);
  const auto time = CMTimeMake(state.time.count(), std::chrono::microseconds::period::den);
  state.frame.reset();
  if (VTCompressionSessionEncodeFrame(session, pixelBuffer(picture), time, kCMTimeInvalid,
                                      (__bridge CFDictionaryRef)options, nullptr,
                                      nullptr) != noErr ||
      VTCompressionSessionCompleteFrames(session, time) != noErr) {
    return std::nullopt;
  }
  return std::move(state.frame);
}

// ---- decoding ----

struct Decoder::State {
  Codec codec{};
  Bytes description; // The one that session was made for.
  Owned<CMVideoFormatDescriptionRef> format;
  Owned<VTDecompressionSessionRef> session;
  std::optional<Picture> picture;

  ~State() { stop(); }

  void stop() {
    if (session) {
      VTDecompressionSessionInvalidate(session.get());
      session.reset();
    }
  }

  static void onPicture(void* const context, void*, const OSStatus status, VTDecodeInfoFlags,
                        const CVImageBufferRef image, CMTime, CMTime) {
    if (status == noErr && image != nullptr) {
      static_cast<State*>(context)->picture = toPicture(image);
    }
  }

  bool start(const std::vector<ByteView>& units) {
    stop();
    std::vector<const std::uint8_t*> starts;
    std::vector<std::size_t> sizes;
    for (const auto unit : units) {
      starts.push_back(reinterpret_cast<const std::uint8_t*>(unit.data()));
      sizes.push_back(unit.size());
    }
    const auto made = codec == Codec::h264 ? CMVideoFormatDescriptionCreateFromH264ParameterSets(
                                                 nullptr, units.size(), starts.data(), sizes.data(),
                                                 kSizeBytes, format.out())
                                           : CMVideoFormatDescriptionCreateFromHEVCParameterSets(
                                                 nullptr, units.size(), starts.data(), sizes.data(),
                                                 kSizeBytes, nullptr, format.out());
    if (made != noErr) {
      return false;
    }
    NSDictionary* attributes = @{
      (__bridge NSString*)kCVPixelBufferIOSurfacePropertiesKey : @{},
      (__bridge NSString*)kCVPixelBufferMetalCompatibilityKey : @YES,
      (__bridge NSString*)
      kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange),
    };
    const VTDecompressionOutputCallbackRecord callback{&onPicture, this};
    if (VTDecompressionSessionCreate(nullptr, format.get(), nullptr,
                                     (__bridge CFDictionaryRef)attributes, &callback,
                                     session.out()) != noErr) {
      return false;
    }
    set(session.get(), kVTDecompressionPropertyKey_RealTime, @YES);
    return true;
  }

  void decode(const Bytes& data) {
    Owned<CMBlockBufferRef> block;
    Owned<CMSampleBufferRef> sample;
    const auto size = data.size();
    // The decoder is done with data before it returns.
    if (CMBlockBufferCreateWithMemoryBlock(nullptr, const_cast<std::byte*>(data.data()), size,
                                           kCFAllocatorNull, nullptr, 0, size, 0,
                                           block.out()) == noErr &&
        CMSampleBufferCreateReady(nullptr, block.get(), format.get(), 1, 0, nullptr, 1, &size,
                                  sample.out()) == noErr) {
      VTDecompressionSessionDecodeFrame(session.get(), sample.get(), 0, nullptr, nullptr);
    }
  }
};

Decoder::Decoder(const Codec codec) : state_{std::make_unique<State>()} {
  state_->codec = codec;
}
Decoder::~Decoder() = default;
Decoder::Decoder(Decoder&&) noexcept = default;
Decoder& Decoder::operator=(Decoder&&) noexcept = default;

bool Decoder::isInHardware() const {
  Owned<CFBooleanRef> result;
  return state_->session &&
         VTSessionCopyProperty(state_->session.get(),
                               kVTDecompressionPropertyKey_UsingHardwareAcceleratedVideoDecoder,
                               nullptr, result.out()) == noErr &&
         result && CFBooleanGetValue(result.get());
}

std::optional<Picture> Decoder::decode(const ByteView frame) {
  auto& state = *state_;
  std::vector<ByteView> description;
  Bytes descriptionBytes;
  Bytes data;
  data.reserve(frame.size() + kSizeBytes);
  for (const auto unit : splitUnits(frame)) {
    if (isDescription(state.codec, unit)) {
      description.push_back(unit);
      addUnit(descriptionBytes, unit);
      continue;
    }
    const auto size = CFSwapInt32HostToBig(static_cast<std::uint32_t>(unit.size()));
    const auto bytes = std::as_bytes(std::span{&size, 1});
    data.insert(data.end(), bytes.begin(), bytes.end());
    data.insert(data.end(), unit.begin(), unit.end());
  }
  if (!description.empty() && (!state.session || descriptionBytes != state.description)) {
    if (!state.start(description)) {
      return std::nullopt;
    }
    state.description = std::move(descriptionBytes);
  }
  state.picture.reset();
  if (state.session && !data.empty()) {
    state.decode(data);
  }
  return std::move(state.picture);
}

} // namespace video
