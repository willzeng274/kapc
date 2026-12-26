#include "picture_node.hpp"

#include <rhi/qrhi.h>

extern "C" {
#include <libavutil/frame.h>
}

namespace ui {
namespace {

// Copies a part of the picture to graphics memory.
class Plane final : public QSGTexture {
public:
  Plane(video::Picture picture, const int number, const bool isPair, const QSize size)
      : picture_{std::move(picture)}, number_{number}, isPair_{isPair}, size_{size} {}

  [[nodiscard]] qint64 comparisonKey() const override { return reinterpret_cast<qint64>(this); }
  [[nodiscard]] QRhiTexture* rhiTexture() const override { return texture_.get(); }
  [[nodiscard]] QSize textureSize() const override { return size_; }
  [[nodiscard]] bool hasAlphaChannel() const override { return false; }
  [[nodiscard]] bool hasMipmaps() const override { return false; }

  void commitTextureOperations(QRhi* const rhi, QRhiResourceUpdateBatch* const updates) override {
    if (texture_) {
      return;
    }
    texture_.reset(rhi->newTexture(isPair_ ? QRhiTexture::RG8 : QRhiTexture::R8, size_));
    texture_->create();
    const auto& frame = *static_cast<const AVFrame*>(picture_.native());
    const auto stride = frame.linesize[number_];
    QRhiTextureSubresourceUploadDescription part;
    part.setData(QByteArray::fromRawData(reinterpret_cast<const char*>(frame.data[number_]),
                                         qsizetype{stride} * size_.height()));
    part.setDataStride(static_cast<quint32>(stride));
    updates->uploadTexture(texture_.get(), QRhiTextureUploadEntry{0, 0, part});
  }

private:
  const video::Picture picture_; // Until it is copied, and that may be later.
  const int number_;
  const bool isPair_;
  const QSize size_;
  std::unique_ptr<QRhiTexture> texture_;
};

} // namespace

Planes toPlanes(const video::Picture& picture) {
  const auto& frame = *static_cast<const AVFrame*>(picture.native());
  const QSize whole{frame.width, frame.height};
  const QSize half{(frame.width + 1) / 2, (frame.height + 1) / 2};
  auto brightness = std::make_unique<Plane>(picture, 0, false, whole);
  if (frame.format == AV_PIX_FMT_NV12) {
    return {{std::move(brightness), std::make_unique<Plane>(picture, 1, true, half), nullptr}};
  }
  return {{std::move(brightness), std::make_unique<Plane>(picture, 1, false, half),
           std::make_unique<Plane>(picture, 2, false, half)}};
}

} // namespace ui
