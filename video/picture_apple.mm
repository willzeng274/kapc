#include "apple.hpp"

#include <VideoToolbox/VideoToolbox.h>

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace video {
namespace {

Owned<CVPixelBufferRef> makeBuffer(const Size size, const OSType format) {
  // An IOSurface is what the encoder and the graphics processor can share.
  NSDictionary* attributes = @{(__bridge NSString*)kCVPixelBufferIOSurfacePropertiesKey : @{}};
  Owned<CVPixelBufferRef> buffer;
  CVPixelBufferCreate(nullptr, static_cast<std::size_t>(size.width),
                      static_cast<std::size_t>(size.height), format,
                      (__bridge CFDictionaryRef)attributes, buffer.out());
  if (!buffer) {
    throw std::bad_alloc{};
  }
  return buffer;
}

Owned<CVPixelBufferRef> makeBgra(const Size size) {
  auto buffer = makeBuffer(size, kCVPixelFormatType_32BGRA);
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

bool isSame(const Picture& one, const Picture& other) {
  const auto a = pixelBuffer(one);
  const auto b = pixelBuffer(other);
  if (one.size() != other.size() ||
      CVPixelBufferGetPixelFormatType(a) != CVPixelBufferGetPixelFormatType(b)) {
    return false;
  }
  CVPixelBufferLockBaseAddress(a, kCVPixelBufferLock_ReadOnly);
  CVPixelBufferLockBaseAddress(b, kCVPixelBufferLock_ReadOnly);
  const auto isSamePlane = [&](const std::size_t plane) {
    const auto width = CVPixelBufferGetWidthOfPlane(a, plane);
    const auto strideA = CVPixelBufferGetBytesPerRowOfPlane(a, plane);
    const auto strideB = CVPixelBufferGetBytesPerRowOfPlane(b, plane);
    const auto used = strideA / width * width; // The rest of a row can be anything.
    const auto* const rowsA =
        static_cast<const std::uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(a, plane));
    const auto* const rowsB =
        static_cast<const std::uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(b, plane));
    for (std::size_t row = 0; row < CVPixelBufferGetHeightOfPlane(a, plane); ++row) {
      if (std::memcmp(rowsA + row * strideA, rowsB + row * strideB, used) != 0) {
        return false;
      }
    }
    return true;
  };
  bool same = true;
  // One that is not in planes has a single one.
  const auto planes = std::max<std::size_t>(CVPixelBufferGetPlaneCount(a), 1);
  for (std::size_t plane = 0; same && plane < planes; ++plane) {
    same = isSamePlane(plane);
  }
  CVPixelBufferUnlockBaseAddress(a, kCVPixelBufferLock_ReadOnly);
  CVPixelBufferUnlockBaseAddress(b, kCVPixelBufferLock_ReadOnly);
  return same;
}

Picture cut(const Picture& picture, const Size size) {
  const auto before = picture.size();
  if (before == size || before.width < size.width || before.height < size.height) {
    return picture;
  }
  const auto from = pixelBuffer(picture);
  const auto buffer = makeBuffer(size, CVPixelBufferGetPixelFormatType(from));
  // From the middle of one to the middle of the other.
  const auto between = [](const int part, const int all) { return (part - all) / 2.0; };
  NSDictionary* place = @{
    (__bridge NSString*)kCVImageBufferCleanApertureWidthKey : @(size.width),
    (__bridge NSString*)kCVImageBufferCleanApertureHeightKey : @(size.height),
    (__bridge NSString*)
    kCVImageBufferCleanApertureHorizontalOffsetKey : @(between(size.width, before.width)),
    (__bridge NSString*)
    kCVImageBufferCleanApertureVerticalOffsetKey : @(between(size.height, before.height)),
  };
  CVBufferSetAttachment(from, kCVImageBufferCleanApertureKey, (__bridge CFDictionaryRef)place,
                        kCVAttachmentMode_ShouldNotPropagate);
  Owned<VTPixelTransferSessionRef> transfer;
  VTPixelTransferSessionCreate(nullptr, transfer.out());
  VTSessionSetProperty(transfer.get(), kVTPixelTransferPropertyKey_ScalingMode,
                       kVTScalingMode_CropSourceToCleanAperture);
  if (VTPixelTransferSessionTransferImage(transfer.get(), from, buffer.get()) != noErr) {
    throw std::runtime_error{"cannot cut the picture"};
  }
  CVBufferRemoveAttachment(from, kCVImageBufferCleanApertureKey);
  return toPicture(buffer.get());
}

} // namespace video
