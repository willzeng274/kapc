#include "capture_pipewire.hpp"

#include "ffmpeg.hpp"

#include <desktop/portal.hpp>

#include <pipewire/pipewire.h>
#include <spa/debug/types.h>
#include <spa/param/video/format-utils.h>
#include <spa/pod/builder.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace video {
namespace {

using desktop::Portal;

// Everything belongs to the thread that waits in captureFromPortal, except what PipeWire
// calls on its own.
struct Stream {
  const Capture::OnPicture& onPicture;
  pw_stream* stream{};
  spa_video_info_raw format{};
  std::atomic<bool> ended{};

  void onFormat(const std::uint32_t id, const spa_pod* const parameter) {
    if (id != SPA_PARAM_Format || parameter == nullptr ||
        spa_format_video_raw_parse(parameter, &format) < 0) {
      return;
    }
    // Memory that can be read here. Not that of a graphics card.
    std::array<std::uint8_t, 1024> bytes{};
    spa_pod_builder builder = SPA_POD_BUILDER_INIT(bytes.data(), bytes.size());
    const auto* const buffers = static_cast<const spa_pod*>(spa_pod_builder_add_object(
        &builder, SPA_TYPE_OBJECT_ParamBuffers, SPA_PARAM_Buffers, SPA_PARAM_BUFFERS_dataType,
        SPA_POD_CHOICE_FLAGS_Int(1 << SPA_DATA_MemPtr | 1 << SPA_DATA_MemFd)));
    const spa_pod* all[]{buffers};
    pw_stream_update_params(stream, all, 1);
  }

  void onFrame() {
    // Only the newest one matters.
    pw_buffer* newest = nullptr;
    while (auto* const next = pw_stream_dequeue_buffer(stream)) {
      if (newest != nullptr) {
        pw_stream_queue_buffer(stream, newest);
      }
      newest = next;
    }
    if (newest == nullptr) {
      return;
    }
    const auto& data = newest->buffer->datas[0];
    const Size size{static_cast<int>(format.size.width), static_cast<int>(format.size.height)};
    // One without pixels only says that the pointer moved.
    if (data.data != nullptr && data.chunk->size > 0 && size.width > 0) {
      if (auto frame = copy(data, size)) {
        onPicture(toPicture(std::move(frame)));
      }
    }
    pw_stream_queue_buffer(stream, newest);
  }

  [[nodiscard]] OwnedFrame copy(const spa_data& data, const Size size) const {
    OwnedFrame frame{av_frame_alloc()};
    frame->width = size.width;
    frame->height = size.height;
    frame->format = format.format == SPA_VIDEO_FORMAT_RGBx || format.format == SPA_VIDEO_FORMAT_RGBA
                        ? AV_PIX_FMT_RGB0
                        : AV_PIX_FMT_BGR0;
    if (av_frame_get_buffer(frame.get(), 0) < 0) {
      return nullptr;
    }
    constexpr int kBytes = 4; // For each pixel.
    const auto row = static_cast<std::size_t>(size.width * kBytes);
    const auto* const from = static_cast<const std::uint8_t*>(data.data) + data.chunk->offset;
    for (int y = 0; y < size.height; ++y) {
      std::memcpy(frame->data[0] + static_cast<std::ptrdiff_t>(y) * frame->linesize[0],
                  from + static_cast<std::ptrdiff_t>(y) * data.chunk->stride, row);
    }
    return frame;
  }
};

const spa_pod* formatFor(spa_pod_builder& builder, const int mostPerSecond) {
  const spa_rectangle usual = SPA_RECTANGLE(1920, 1080);
  const spa_rectangle least = SPA_RECTANGLE(1, 1);
  const spa_rectangle most = SPA_RECTANGLE(16384, 16384);
  const spa_fraction changes = SPA_FRACTION(0, 1); // Only when something changes.
  const spa_fraction limit = SPA_FRACTION(static_cast<std::uint32_t>(mostPerSecond), 1);
  const spa_fraction slowest = SPA_FRACTION(1, 1);
  return static_cast<const spa_pod*>(spa_pod_builder_add_object(
      &builder, SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat, SPA_FORMAT_mediaType,
      SPA_POD_Id(SPA_MEDIA_TYPE_video), SPA_FORMAT_mediaSubtype, SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw),
      SPA_FORMAT_VIDEO_format,
      SPA_POD_CHOICE_ENUM_Id(5, SPA_VIDEO_FORMAT_BGRx, SPA_VIDEO_FORMAT_BGRx, SPA_VIDEO_FORMAT_BGRA,
                             SPA_VIDEO_FORMAT_RGBx, SPA_VIDEO_FORMAT_RGBA),
      SPA_FORMAT_VIDEO_size, SPA_POD_CHOICE_RANGE_Rectangle(&usual, &least, &most),
      SPA_FORMAT_VIDEO_framerate, SPA_POD_Fraction(&changes), SPA_FORMAT_VIDEO_maxFramerate,
      SPA_POD_CHOICE_RANGE_Fraction(&limit, &slowest, &limit)));
}

} // namespace

std::vector<Screen> screensOfPortal() {
  std::vector<Screen> result;
  for (const auto& stream : Portal::shared().streams()) {
    const Size size{stream.width, stream.height};
    result.push_back({.id = stream.node,
                      .name = "Screen " + std::to_string(result.size() + 1),
                      .pixels = size,
                      .left = stream.left,
                      .top = stream.top,
                      .place = size});
  }
  if (result.empty()) {
    // Nobody knows before the user allowed it, but others have to be able to ask for one.
    constexpr Size kUsual{1920, 1080};
    result.push_back({.id = 0, .name = "Screen", .pixels = kUsual, .place = kUsual});
  }
  return result;
}

void captureFromPortal(const std::uint32_t screen, const int mostPerSecond,
                       const std::atomic<bool>& wanted, const Capture::OnPicture& onPicture) {
  static std::once_flag once;
  std::call_once(once, [] { pw_init(nullptr, nullptr); });
  const int descriptor = Portal::shared().openPipeWire();
  if (descriptor < 0) {
    return;
  }
  auto* const loop = pw_thread_loop_new("kapc", nullptr);
  auto* const context = pw_context_new(pw_thread_loop_get_loop(loop), nullptr, 0);
  pw_thread_loop_lock(loop);
  pw_thread_loop_start(loop);
  Stream stream{.onPicture = onPicture};
  pw_stream_events events{};
  events.version = PW_VERSION_STREAM_EVENTS;
  events.state_changed = [](void* const to, pw_stream_state, const pw_stream_state state,
                            const char*) {
    if (state == PW_STREAM_STATE_ERROR || state == PW_STREAM_STATE_UNCONNECTED) {
      static_cast<Stream*>(to)->ended = true;
    }
  };
  events.param_changed = [](void* const to, const std::uint32_t id, const spa_pod* const value) {
    static_cast<Stream*>(to)->onFormat(id, value);
  };
  events.process = [](void* const to) { static_cast<Stream*>(to)->onFrame(); };
  spa_hook listener{};
  // It closes the descriptor.
  auto* const core = pw_context_connect_fd(context, descriptor, nullptr, 0);
  if (core != nullptr) {
    stream.stream =
        pw_stream_new(core, "kapc",
                      pw_properties_new(PW_KEY_MEDIA_TYPE, "Video", PW_KEY_MEDIA_CATEGORY,
                                        "Capture", PW_KEY_MEDIA_ROLE, "Screen", nullptr));
    pw_stream_add_listener(stream.stream, &listener, &events, &stream);
    std::array<std::uint8_t, 1024> bytes{};
    spa_pod_builder builder = SPA_POD_BUILDER_INIT(bytes.data(), bytes.size());
    const spa_pod* formats[]{formatFor(builder, mostPerSecond)};
    pw_stream_connect(
        stream.stream, PW_DIRECTION_INPUT, screen,
        static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS),
        formats, 1);
  }
  pw_thread_loop_unlock(loop);
  // Only to end. Pictures come on another thread.
  constexpr auto kLookEvery = std::chrono::milliseconds{20};
  while (core != nullptr && wanted && !stream.ended) {
    std::this_thread::sleep_for(kLookEvery);
  }
  pw_thread_loop_lock(loop);
  if (stream.stream != nullptr) {
    pw_stream_destroy(stream.stream);
  }
  if (core != nullptr) {
    pw_core_disconnect(core);
  }
  pw_thread_loop_unlock(loop);
  pw_thread_loop_stop(loop);
  pw_context_destroy(context);
  pw_thread_loop_destroy(loop);
}

} // namespace video
