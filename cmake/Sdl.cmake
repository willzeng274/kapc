# https://libsdl.org, zlib licence
include(FetchContent)
FetchContent_Declare(
  sdl
  URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz
  URL_HASH SHA256=60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427
  SYSTEM
)
set(SDL_SHARED OFF)
set(SDL_STATIC ON)
set(SDL_TEST_LIBRARY OFF)
# Nothing here uses these.
foreach(PART CAMERA HAPTIC HIDAPI JOYSTICK POWER SENSOR)
  set(SDL_${PART} OFF)
endforeach()
block()
  set(CMAKE_DISABLE_PRECOMPILE_HEADERS ON) # ccache cannot keep what uses one.
  FetchContent_MakeAvailable(sdl)
endblock()
