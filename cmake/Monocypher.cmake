# https://github.com/LoupVaillant/Monocypher, BSD 2-clause or CC0
include(FetchContent)
FetchContent_Declare(
  monocypher
  URL https://github.com/LoupVaillant/Monocypher/archive/refs/tags/4.0.3.tar.gz
  URL_HASH SHA256=a7cbae546fbdc489bca632c3747e1ceb8ca3d4bd39e2706a0916f28ccd280e50
)
FetchContent_MakeAvailable(monocypher)
add_library(
  monocypher STATIC "${monocypher_SOURCE_DIR}/src/monocypher.c"
                    "${monocypher_SOURCE_DIR}/src/optional/monocypher-ed25519.c"
)
target_include_directories(
  monocypher SYSTEM PUBLIC "${monocypher_SOURCE_DIR}/src" "${monocypher_SOURCE_DIR}/src/optional"
)
