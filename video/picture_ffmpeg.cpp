#include "ffmpeg.hpp"

#include <cstring>
#include <stdexcept>

namespace video {
namespace {

OwnedFrame makeFrame(const Size size, const AVPixelFormat format) {
  OwnedFrame frame{av_frame_alloc()};
  if (!frame) {
    throw std::bad_alloc{};
  }
  frame->width = size.width;
  frame->height = size.height;
  frame->format = format;
  if (av_frame_get_buffer(frame.get(), 0) < 0) {
    throw std::bad_alloc{};
  }
  return frame;
}

} // namespace

OwnedFrame Converter::convert(const AVFrame& from, const AVPixelFormat format, const Size size) {
  context_ = sws_getCachedContext(context_, from.width, from.height,
                                  static_cast<AVPixelFormat>(from.format), size.width, size.height,
                                  format, SWS_BILINEAR, nullptr, nullptr, nullptr);
  if (context_ == nullptr) {
    throw std::runtime_error{"cannot convert the picture"};
  }
  // Colours are always BT.709, where black is 16 and white 235.
  constexpr int kOne = 1 << 16;
  const auto* const colours = sws_getCoefficients(SWS_CS_ITU709);
  sws_setColorspaceDetails(context_, colours, 0, colours, 0, 0, kOne, kOne);
  auto to = makeFrame(size, format);
  sws_scale(context_, from.data, from.linesize, 0, from.height, to->data, to->linesize);
  return to;
}

Picture fromPixels(const std::span<const std::uint32_t> pixels, const Size size) {
  auto frame = makeFrame(size, AV_PIX_FMT_BGRA);
  const auto width = static_cast<std::size_t>(size.width);
  for (int row = 0; row < size.height; ++row) {
    std::memcpy(frame->data[0] + row * frame->linesize[0],
                pixels.subspan(static_cast<std::size_t>(row) * width, width).data(),
                width * sizeof(std::uint32_t));
  }
  return toPicture(std::move(frame));
}

std::vector<std::uint32_t> toPixels(const Picture& picture) {
  const auto bgra = Converter{}.convert(*frame(picture), AV_PIX_FMT_BGRA, picture.size());
  const auto width = static_cast<std::size_t>(bgra->width);
  std::vector<std::uint32_t> pixels(width * static_cast<std::size_t>(bgra->height));
  for (int row = 0; row < bgra->height; ++row) {
    std::memcpy(&pixels[static_cast<std::size_t>(row) * width],
                bgra->data[0] + row * bgra->linesize[0], width * sizeof(std::uint32_t));
  }
  return pixels;
}

bool isSame(const Picture& one, const Picture& other) {
  const auto& a = *frame(one);
  const auto& b = *frame(other);
  if (one.size() != other.size() || a.format != b.format) {
    return false;
  }
  const auto format = static_cast<AVPixelFormat>(a.format);
  const auto* const about = av_pix_fmt_desc_get(format);
  for (int plane = 0; plane < av_pix_fmt_count_planes(format); ++plane) {
    const bool isColour = plane == 1 || plane == 2;
    const int rows = isColour ? AV_CEIL_RSHIFT(a.height, about->log2_chroma_h) : a.height;
    const int used = av_image_get_linesize(format, a.width, plane);
    if (a.data[plane] == nullptr || b.data[plane] == nullptr || used < 0) {
      return false;
    }
    for (int row = 0; row < rows; ++row) {
      if (std::memcmp(a.data[plane] + row * a.linesize[plane],
                      b.data[plane] + row * b.linesize[plane],
                      static_cast<std::size_t>(used)) != 0) {
        return false;
      }
    }
  }
  return true;
}

Picture cut(const Picture& picture, const Size size) {
  if (picture.size().width < size.width || picture.size().height < size.height) {
    return picture;
  }
  OwnedFrame part{av_frame_clone(frame(picture))}; // The same memory.
  if (!part) {
    throw std::bad_alloc{};
  }
  part->width = size.width;
  part->height = size.height;
  return toPicture(std::move(part));
}

} // namespace video
