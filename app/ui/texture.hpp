#pragma once

#include <video/picture.hpp>

#include <SDL3/SDL.h>

namespace app {

// A picture to draw, without a copy where that is possible. Uses the texture again
// if it fits. The picture has to live as long as the texture shows it.
[[nodiscard]] SDL_Texture* toTexture(SDL_Renderer* renderer, const video::Picture& picture,
                                     SDL_Texture* before);

} // namespace app
