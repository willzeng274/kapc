#include "apple.hpp"

#include <VideoToolbox/VideoToolbox.h>

#include <cstring>
#include <stdexcept>

namespace video {
namespace {

Owned<CVPixelBufferRef> makeBgra(const Size size) {
  // An IOSurface is what the encoder and the graphics processor can share.
  NSDictionary* attributes = @{(__bridge NSString*)kCVPixelBufferIOSurfacePropertiesKey : @{}};
  Owned<CVPixelBufferRef> buffer;
  CVPixelBufferCreate(nullptr, static_cast<std::size_t>(size.width),
                      static_cast<std::size_t>(size.height), kCVPixelFormatType_32BGRA,
                      (__bridge CFDictionaryRef)attributes, buffer.out());
  if (!buffer) {
    throw std::bad_alloc{};
  }
  CVBufferSetAttachment(buffer.get(), kCVImageBufferColorPrimariesKey,
                        kCVImageBufferColorPrimaries_ITU_R_709_2,
                        kCVAttachmentMode_ShouldPropagate);
  CVBufferSetAttachment(buffer.get(), kCVImageBufferTransferFunctionKey,
                        kCVImageBufferTransferFunction_sRGB, kCVAttachmentMode_ShouldPropagate);
  return buffer;
}

// Calls use with each row of the picture in memory.
template <typename Use>
void forRows(const CVPixelBufferRef buffer, const Size size, const CVPixelBufferLockFlags flags,
             const Use& use) {
  CVPixelBufferLockBaseAddress(buffer, flags);
  auto* const base = static_cast<std::uint8_t*>(CVPixelBufferGetBaseAddress(buffer));
  const auto stride = CVPixelBufferGetBytesPerRow(buffer);
  for (int row = 0; row < size.height; ++row) {
    use(static_cast<std::size_t>(row), base + static_cast<std::size_t>(row) * stride);
  }
  CVPixelBufferUnlockBaseAddress(buffer, flags);
}

} // namespace

Picture fromPixels(const std::span<const std::uint32_t> pixels, const Size size) {
  const auto buffer = makeBgra(size);
  const auto width = static_cast<std::size_t>(size.width);
  forRows(buffer.get(), size, 0, [&](const std::size_t row, std::uint8_t* const to) {
    std::memcpy(to, pixels.subspan(row * width, width).data(), width * sizeof(std::uint32_t));
  });
  return toPicture(buffer.get());
}

std::vector<std::uint32_t> toPixels(const Picture& picture) {
  const auto size = picture.size();
  const auto buffer = makeBgra(size);
  Owned<VTPixelTransferSessionRef> transfer;
  VTPixelTransferSessionCreate(nullptr, transfer.out());
  if (VTPixelTransferSessionTransferImage(transfer.get(), pixelBuffer(picture), buffer.get()) !=
      noErr) {
    throw std::runtime_error{"cannot read the picture"};
  }
  const auto width = static_cast<std::size_t>(size.width);
  std::vector<std::uint32_t> pixels(width * static_cast<std::size_t>(size.height));
  forRows(buffer.get(), size, kCVPixelBufferLock_ReadOnly,
          [&](const std::size_t row, const std::uint8_t* const from) {
            std::memcpy(&pixels[row * width], from, width * sizeof(std::uint32_t));
          });
  return pixels;
}

} // namespace video
