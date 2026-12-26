#include "texture.hpp"

namespace app {

SDL_Texture* toTexture(SDL_Renderer* const renderer, const video::Picture& picture,
                       SDL_Texture* const before) {
  SDL_DestroyTexture(before);
  const auto properties = SDL_CreateProperties();
  SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_NV12);
  SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_COLORSPACE_NUMBER,
                        SDL_COLORSPACE_BT709_LIMITED);
  SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, picture.size().width);
  SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, picture.size().height);
  SDL_SetPointerProperty(properties, SDL_PROP_TEXTURE_CREATE_METAL_PIXELBUFFER_POINTER,
                         picture.native());
  auto* const texture = SDL_CreateTextureWithProperties(renderer, properties);
  SDL_DestroyProperties(properties);
  return texture;
}

} // namespace app
