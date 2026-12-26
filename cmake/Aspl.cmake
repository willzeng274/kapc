# https://github.com/gavv/libASPL, MIT. For the audio driver on macOS.
include(FetchContent)
FetchContent_Declare(
  aspl
  URL https://github.com/gavv/libASPL/archive/refs/tags/v3.1.2.tar.gz
  URL_HASH SHA256=428f1ed5cecea725ac4e2db3ab65889a72d133cff8d23ac21b07bf6e2f0561e4
  SOURCE_SUBDIR none # Its own CMake files need a clone with git.
)
FetchContent_MakeAvailable(aspl)
file(GLOB SOURCES "${aspl_SOURCE_DIR}/src/*.cpp")
add_library(aspl STATIC ${SOURCES})
target_include_directories(aspl SYSTEM PUBLIC "${aspl_SOURCE_DIR}/include")
target_link_libraries(aspl PUBLIC "-framework CoreAudio" "-framework CoreFoundation")
