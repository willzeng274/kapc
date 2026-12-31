#include "ffmpeg.hpp"

#include <video/codec.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <optional>

namespace video {
namespace {

AVCodecID toId(const Codec codec) {
  return codec == Codec::h264 ? AV_CODEC_ID_H264 : AV_CODEC_ID_HEVC;
}

// An encoder of FFmpeg, and how to make it answer at once. Only those that can
// change their rate without starting again.
struct Choice {
  const char* name;
  Codec codec;
  std::initializer_list<std::pair<const char*, const char*>> options;
};

// The first that works is used. Graphics cards come first, as they are faster
// and leave the processor alone.
const Choice kChoices[]{
    {"h264_nvenc", Codec::h264, {{"preset", "p1"}, {"tune", "ull"}, {"zerolatency", "1"}}},
    {"hevc_nvenc", Codec::hevc, {{"preset", "p1"}, {"tune", "ull"}, {"zerolatency", "1"}}},
    {"h264_qsv", Codec::h264, {{"preset", "veryfast"}, {"async_depth", "1"}}},
    {"hevc_qsv", Codec::hevc, {{"preset", "veryfast"}, {"async_depth", "1"}}},
    {"libx264",
     Codec::h264,
     {{"preset", "superfast"}, {"tune", "zerolatency"}, {"x264-params", "scenecut=0"}}},
};

// The encoder may use a second's worth at once, for example for a whole frame.
constexpr int kLimitSeconds = 1;
// The first picture says what it really is.
constexpr double kFirstRate = 20e6 / 8;

// These encoders share the rate out over as many pictures as were announced. When fewer come, each
// may take more, or most of the rate would not be used. New rates disturb them, so small changes do
// not count.
constexpr double kNewBetween = 0.3;
constexpr double kOtherRate = 1.15;

void setRate(AVCodecContext& context, const double bytesPerSecond, const double share) {
  context.bit_rate = std::llround(bytesPerSecond * share * 8);
  context.rc_max_rate = context.bit_rate;
  context.rc_buffer_size = static_cast<int>(bytesPerSecond * 8 * kLimitSeconds);
}

AVPixelFormat inputFormat(const AVCodec& codec) {
  return std::strncmp(codec.name, "lib", 3) == 0 ? AV_PIX_FMT_YUV420P : AV_PIX_FMT_NV12;
}

} // namespace

// ---- encoding ----

struct Encoder::State {
  OwnedContext context;
  Converter converter;
  OwnedPacket packet{av_packet_alloc()};
  double bytesPerSecond{kFirstRate};
  double share{1};  // Of the rate for one picture, in those that were announced.
  double longest{}; // Seconds that one picture may take at most.
  double between{}; // Seconds from one picture to the next.
  std::optional<std::chrono::steady_clock::time_point> before;
  std::int64_t count{};

  // How many announced pictures one is worth.
  double shareNow() {
    const auto now = std::chrono::steady_clock::now();
    const double announced = av_q2d(context->time_base);
    const std::chrono::duration<double> since = now - before.value_or(now);
    before = now;
    const double last = std::clamp(since.count(), announced, longest);
    between = between == 0 ? last : between + (last - between) * kNewBetween;
    return between / announced;
  }

  bool open(const Choice& choice, const Size size, const Encoder::Pace pace) {
    const auto* const codec = avcodec_find_encoder_by_name(choice.name);
    if (codec == nullptr) {
      return false;
    }
    context.reset(avcodec_alloc_context3(codec));
    context->width = size.width;
    context->height = size.height;
    context->pix_fmt = inputFormat(*codec);
    context->time_base = {1, pace.most};
    longest = 1.0 / pace.least;
    context->framerate = {pace.most, 1};
    context->color_primaries = AVCOL_PRI_BT709;
    context->color_trc = AVCOL_TRC_BT709;
    context->colorspace = AVCOL_SPC_BT709;
    context->color_range = AVCOL_RANGE_MPEG;
    context->max_b_frames = 0;
    context->gop_size = INT32_MAX; // Whole frames only when asked for.
    setRate(*context, kFirstRate, 1);
    for (const auto& [name, value] : choice.options) {
      av_opt_set(context->priv_data, name, value, 0);
    }
    // A frame that is asked for must be one that a decoder can start with.
    av_opt_set(context->priv_data, "forced-idr", "1", 0);
    return avcodec_open2(context.get(), codec, nullptr) == 0;
  }
};

Encoder::Encoder(std::unique_ptr<State> state) : state_{std::move(state)} {}
Encoder::~Encoder() = default;
Encoder::Encoder(Encoder&&) noexcept = default;
Encoder& Encoder::operator=(Encoder&&) noexcept = default;

std::optional<Encoder> Encoder::make(const Codec codec, const Size size, const Pace pace) {
  av_log_set_level(AV_LOG_FATAL); // Trying what does not exist is normal here.
  auto state = std::make_unique<State>();
  for (const auto& choice : kChoices) {
    if (choice.codec == codec && state->open(choice, size, pace)) {
      return Encoder{std::move(state)};
    }
  }
  return std::nullopt;
}

std::optional<Frame> Encoder::encode(const Picture& picture, const double bytesPerSecond,
                                     const bool whole) {
  auto& state = *state_;
  auto& context = *state.context;
  const double share = state.shareNow();
  const double isOther = share / state.share;
  if (state.bytesPerSecond != bytesPerSecond || isOther > kOtherRate || isOther < 1 / kOtherRate) {
    state.bytesPerSecond = bytesPerSecond;
    state.share = share;
    setRate(context, bytesPerSecond, share);
  }
  const auto input =
      state.converter.convert(*frame(picture), context.pix_fmt, {context.width, context.height});
  input->pts = state.count++;
  input->pict_type = whole ? AV_PICTURE_TYPE_I : AV_PICTURE_TYPE_NONE;
  if (avcodec_send_frame(&context, input.get()) < 0) {
    return std::nullopt;
  }
  const int result = avcodec_receive_packet(&context, state.packet.get());
  if (result == AVERROR(EAGAIN)) {
    return Frame{};
  }
  if (result < 0) {
    return std::nullopt;
  }
  const auto* const data = reinterpret_cast<const std::byte*>(state.packet->data);
  return Frame{.codec = context.codec_id == AV_CODEC_ID_H264 ? Codec::h264 : Codec::hevc,
               .whole = (state.packet->flags & AV_PKT_FLAG_KEY) != 0,
               .bytes = {data, data + state.packet->size}};
}

// ---- decoding ----

struct Decoder::State {
  OwnedContext context;
  OwnedPacket packet{av_packet_alloc()};
  bool hadWhole{};
};

Decoder::Decoder(const Codec codec) : state_{std::make_unique<State>()} {
  av_log_set_level(AV_LOG_FATAL); // Damaged frames are not worth a line each.
  const auto* const decoder = avcodec_find_decoder(toId(codec));
  state_->context.reset(avcodec_alloc_context3(decoder));
  // Several frames at once would be faster, but each would arrive later.
  state_->context->thread_type = FF_THREAD_SLICE;
  state_->context->thread_count = 0;
  state_->context->flags |= AV_CODEC_FLAG_LOW_DELAY;
  if (decoder == nullptr || avcodec_open2(state_->context.get(), decoder, nullptr) < 0) {
    state_->context.reset();
  }
}
Decoder::~Decoder() = default;
Decoder::Decoder(Decoder&&) noexcept = default;
Decoder& Decoder::operator=(Decoder&&) noexcept = default;

bool Decoder::isInHardware() const {
  return false;
}

std::optional<Picture> Decoder::decode(const std::span<const std::byte> bytes) {
  auto& state = *state_;
  if (!state.context || bytes.empty() ||
      av_new_packet(state.packet.get(), static_cast<int>(bytes.size())) < 0) {
    return std::nullopt;
  }
  std::memcpy(state.packet->data, bytes.data(), bytes.size());
  const int sent = avcodec_send_packet(state.context.get(), state.packet.get());
  av_packet_unref(state.packet.get());
  OwnedFrame frame{av_frame_alloc()};
  if (sent < 0 || avcodec_receive_frame(state.context.get(), frame.get()) < 0) {
    return std::nullopt;
  }
  state.hadWhole |= (frame->flags & AV_FRAME_FLAG_KEY) != 0;
  if (!state.hadWhole || frame->decode_error_flags != 0) {
    return std::nullopt;
  }
  return toPicture(std::move(frame));
}

} // namespace video
