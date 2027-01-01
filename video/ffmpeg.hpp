#pragma once

#include <video/picture.hpp>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
}

#include <memory>
#include <new>

namespace video {

template <auto kFree> struct Free {
  template <typename Object> void operator()(Object* object) const { kFree(&object); }
};
using OwnedFrame = std::unique_ptr<AVFrame, Free<av_frame_free>>;
using OwnedPacket = std::unique_ptr<AVPacket, Free<av_packet_free>>;
using OwnedContext = std::unique_ptr<AVCodecContext, Free<avcodec_free_context>>;

[[nodiscard]] inline const AVFrame* frame(const Picture& picture) {
  return static_cast<const AVFrame*>(picture.native());
}

[[nodiscard]] inline Picture toPicture(OwnedFrame frame) {
  const Size size{frame->width, frame->height};
  return Picture{Picture::Native{frame.release(),
                                 [](void* native) {
                                   auto* owned = static_cast<AVFrame*>(native);
                                   av_frame_free(&owned);
                                 }},
                 size};
}

// Turns pictures into another format and size.
class Converter {
public:
  Converter() = default;
  ~Converter() { sws_freeContext(context_); }
  Converter(const Converter&) = delete;
  Converter& operator=(const Converter&) = delete;

  [[nodiscard]] OwnedFrame convert(const AVFrame& from, AVPixelFormat format, Size size);

private:
  SwsContext* context_{};
};

} // namespace video
