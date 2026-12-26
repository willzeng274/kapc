#include "picture_node.hpp"

#include <rhi/qrhi.h>
#include <rhi/qrhi_platform.h>

#import <CoreVideo/CoreVideo.h>
#import <Metal/Metal.h>

namespace ui {
namespace {

// The part of the picture that stays where the decoder wrote it.
class Plane final : public QSGTexture {
public:
  Plane(video::Picture picture, const std::size_t number)
      : picture_{std::move(picture)}, number_{number} {}
  ~Plane() override {
    if (metal_ != nullptr) {
      CFRelease(metal_);
    }
  }

  [[nodiscard]] qint64 comparisonKey() const override { return reinterpret_cast<qint64>(this); }
  [[nodiscard]] QRhiTexture* rhiTexture() const override { return texture_.get(); }
  [[nodiscard]] QSize textureSize() const override {
    auto* const pixels = static_cast<CVPixelBufferRef>(picture_.native());
    return {static_cast<int>(CVPixelBufferGetWidthOfPlane(pixels, number_)),
            static_cast<int>(CVPixelBufferGetHeightOfPlane(pixels, number_))};
  }
  [[nodiscard]] bool hasAlphaChannel() const override { return false; }
  [[nodiscard]] bool hasMipmaps() const override { return false; }

  void commitTextureOperations(QRhi* const rhi, QRhiResourceUpdateBatch*) override {
    if (texture_ || rhi->backend() != QRhi::Metal) {
      return;
    }
    // One for the program. It keeps what can be used again.
    static CVMetalTextureCacheRef cache = nullptr;
    if (cache == nullptr) {
      // Qt declares it as a class, which it is not.
      const auto* const handles = static_cast<const QRhiMetalNativeHandles*>(rhi->nativeHandles());
      const auto device = (__bridge id<MTLDevice>)(__bridge void*)handles->dev;
      CVMetalTextureCacheCreate(nullptr, nullptr, device, nullptr, &cache);
    }
    const auto size = textureSize();
    const bool isBrightness = number_ == 0;
    if (CVMetalTextureCacheCreateTextureFromImage(
            nullptr, cache, static_cast<CVPixelBufferRef>(picture_.native()), nullptr,
            isBrightness ? MTLPixelFormatR8Unorm : MTLPixelFormatRG8Unorm,
            static_cast<std::size_t>(size.width()), static_cast<std::size_t>(size.height()),
            number_, &metal_) != kCVReturnSuccess) {
      return;
    }
    texture_.reset(rhi->newTexture(isBrightness ? QRhiTexture::R8 : QRhiTexture::RG8, size));
    const id<MTLTexture> native = CVMetalTextureGetTexture(metal_);
    texture_->createFrom(
        {.object = reinterpret_cast<quint64>((__bridge void*)native), .layout = 0});
  }

private:
  const video::Picture picture_;
  const std::size_t number_;
  CVMetalTextureRef metal_{};
  std::unique_ptr<QRhiTexture> texture_;
};

} // namespace

Planes toPlanes(const video::Picture& picture) {
  return {{std::make_unique<Plane>(picture, 0), std::make_unique<Plane>(picture, 1), nullptr}};
}

} // namespace ui
