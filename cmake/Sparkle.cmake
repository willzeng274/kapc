# https://sparkle-project.org, MIT
include(FetchContent)
FetchContent_Declare(
  sparkle
  URL https://github.com/sparkle-project/Sparkle/releases/download/2.11.1/Sparkle-2.11.1.tar.xz
  URL_HASH SHA256=d1ab0b72bb04127d1bc3c530a65521a69399149c772d18937e4b5a18a73ade98
)
FetchContent_MakeAvailable(sparkle)
