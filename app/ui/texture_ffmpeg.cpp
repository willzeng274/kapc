#include "texture.hpp"

extern "C" {
#include <libavutil/frame.h>
}

namespace app {
namespace {

bool fits(SDL_Texture* const texture, const SDL_PixelFormat format, const video::Size size) {
  return texture != nullptr && texture->format == format && texture->w == size.width &&
         texture->h == size.height;
}

} // namespace

SDL_Texture* toTexture(SDL_Renderer* const renderer, const video::Picture& picture,
                       SDL_Texture* const before) {
  const auto& frame = *static_cast<const AVFrame*>(picture.native());
  const bool isTwoPlanes = frame.format == AV_PIX_FMT_NV12;
  const auto format = isTwoPlanes ? SDL_PIXELFORMAT_NV12 : SDL_PIXELFORMAT_IYUV;
  auto* texture = before;
  if (!fits(before, format, picture.size())) {
    SDL_DestroyTexture(before);
    const auto properties = SDL_CreateProperties();
    SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, format);
    SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_COLORSPACE_NUMBER,
                          SDL_COLORSPACE_BT709_LIMITED);
    SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER,
                          SDL_TEXTUREACCESS_STREAMING);
    SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, frame.width);
    SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, frame.height);
    texture = SDL_CreateTextureWithProperties(renderer, properties);
    SDL_DestroyProperties(properties);
  }
  if (isTwoPlanes) {
    SDL_UpdateNVTexture(texture, nullptr, frame.data[0], frame.linesize[0], frame.data[1],
                        frame.linesize[1]);
  } else {
    SDL_UpdateYUVTexture(texture, nullptr, frame.data[0], frame.linesize[0], frame.data[1],
                         frame.linesize[1], frame.data[2], frame.linesize[2]);
  }
  return texture;
}

} // namespace app
