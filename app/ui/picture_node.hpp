#pragma once

#include <video/picture.hpp>

#include <QRectF>
#include <QSGGeometryNode>
#include <QSGTexture>

#include <array>
#include <memory>

namespace ui {

// One of the two or three planes of a picture, in graphics memory. Where the decoder
// leaves the picture there, nothing is copied.
struct Planes {
  std::array<std::unique_ptr<QSGTexture>, 3> textures{}; // The last one may be empty.
};
[[nodiscard]] Planes toPlanes(const video::Picture& picture);

// Draws a picture. Only for the thread that draws.
class PictureNode final : public QSGGeometryNode {
public:
  PictureNode();
  ~PictureNode() override;

  void show(const video::Picture& picture);
  void setPlace(const QRectF& place);

private:
  QSGGeometry geometry_;
};

} // namespace ui
