#include "picture_node.hpp"

#include <QSGMaterial>

#include <cstring>

namespace ui {
namespace {

struct Material final : QSGMaterial {
  Planes planes;

  [[nodiscard]] QSGMaterialType* type() const override {
    static QSGMaterialType type;
    return &type;
  }
  [[nodiscard]] QSGMaterialShader* createShader(QSGRendererInterface::RenderMode) const override;
  [[nodiscard]] int compare(const QSGMaterial* const other) const override {
    return this < other ? -1 : this > other ? 1 : 0; // Each has its own picture.
  }
};

class Shader final : public QSGMaterialShader {
public:
  Shader() {
    setShaderFileName(VertexStage, QStringLiteral(":/kapc/shaders/picture.vert.qsb"));
    setShaderFileName(FragmentStage, QStringLiteral(":/kapc/shaders/picture.frag.qsb"));
  }

  bool updateUniformData(RenderState& state, QSGMaterial* const now, QSGMaterial*) override {
    // As in the shader.
    struct Values {
      float matrix[16];
      float opacity;
      float planes;
    } values{};
    std::memcpy(values.matrix, state.combinedMatrix().constData(), sizeof(values.matrix));
    values.opacity = state.opacity();
    values.planes = static_cast<Material*>(now)->planes.textures[2] ? 3 : 2;
    std::memcpy(state.uniformData()->data(), &values, sizeof(values));
    return true;
  }

  void updateSampledImage(RenderState& state, const int binding, QSGTexture** const texture,
                          QSGMaterial* const now, QSGMaterial*) override {
    const auto& textures = static_cast<Material*>(now)->planes.textures;
    const auto plane = static_cast<std::size_t>(binding - 1);
    auto* const used = (textures[plane] ? textures[plane] : textures[1]).get();
    used->setFiltering(QSGTexture::Linear);
    used->commitTextureOperations(state.rhi(), state.resourceUpdateBatch());
    *texture = used;
  }
};

QSGMaterialShader* Material::createShader(QSGRendererInterface::RenderMode) const {
  return new Shader;
}

constexpr int kCorners = 4; // Of the picture.

} // namespace

PictureNode::PictureNode() : geometry_{QSGGeometry::defaultAttributes_TexturedPoint2D(), kCorners} {
  setGeometry(&geometry_);
  setMaterial(new Material);
  setFlag(OwnsMaterial);
}
PictureNode::~PictureNode() = default;

void PictureNode::show(const video::Picture& picture) {
  static_cast<Material*>(material())->planes = toPlanes(picture);
  markDirty(DirtyMaterial);
}

void PictureNode::setPlace(const QRectF& place) {
  QSGGeometry::updateTexturedRectGeometry(&geometry_, place, {0, 0, 1, 1});
  markDirty(DirtyGeometry);
}

} // namespace ui
