# Compares kapb with FlatBuffers and Cap'n Proto. Neither is used anywhere else.

include(FetchContent)

# https://github.com/google/flatbuffers, Apache 2.0
set(FLATBUFFERS_BUILD_TESTS OFF)
set(FLATBUFFERS_INSTALL OFF)
FetchContent_Declare(
  flatbuffers
  URL https://github.com/google/flatbuffers/archive/refs/tags/v26.12.11.tar.gz
  URL_HASH SHA256=e08a67d118193cde575ad720f8c153984cfa2309971343cf7196612e689cb301
  SYSTEM
)

# https://github.com/capnproto/capnproto, MIT
set(WITH_OPENSSL OFF)
set(WITH_ZLIB OFF)
FetchContent_Declare(
  capnproto
  URL https://github.com/capnproto/capnproto/archive/refs/tags/v1.6.1.tar.gz
  URL_HASH SHA256=b293b30426b0cb7cf528a24c118ba484aaf9fbed887b723aded02ce4f369bfa2
  SYSTEM
)

# Cap'n Proto does not build without them.
set(CMAKE_CXX_EXTENSIONS ON)
# Their own tests are not ours to run.
set(BUILD_TESTING OFF)
FetchContent_MakeAvailable(flatbuffers capnproto)

kapb_schema_library(bench_kapb_schema messages.kapb)

add_custom_command(
  OUTPUT messages_generated.h
  COMMAND flatc --cpp -o "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/messages.fbs"
  DEPENDS flatc messages.fbs
  VERBATIM
)
set(CAPNPC_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}")
capnp_generate_cpp(CAPNP_SOURCES CAPNP_HEADERS messages.capnp)

add_executable(
  kapb_bench
  main.cpp
  with_kapb.cpp
  with_flatbuffers.cpp
  with_capnproto.cpp
  messages_generated.h
  ${CAPNP_SOURCES}
)
target_include_directories(kapb_bench SYSTEM PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(kapb_bench PRIVATE bench_kapb_schema flatbuffers CapnProto::capnp)
