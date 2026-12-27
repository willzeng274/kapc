# https://github.com/nothings/stb, in the public domain
include(FetchContent)
FetchContent_Declare(
  stb_image_write
  URL https://raw.githubusercontent.com/nothings/stb/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_image_write.h
  URL_HASH SHA256=5d89edc8bffd848f3e138b2a1dbec67aadbed591894bde16ade7c83dc233af9b
  DOWNLOAD_NO_EXTRACT ON
)
FetchContent_MakeAvailable(stb_image_write)
add_library(stb_image_write INTERFACE)
target_include_directories(stb_image_write SYSTEM INTERFACE "${stb_image_write_SOURCE_DIR}")
