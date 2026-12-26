include(Monocypher)

kapb_schema_library(call_schema call.kapb)
kapb_schema_library(wire_schema wire.kapb)

add_library(
  net STATIC
  address.cpp
  arrivals.cpp
  crypto.cpp
  endpoint.cpp
  handshake.cpp
  link.cpp
  pairing.cpp
  ranges.cpp
  rate.cpp
  socket.cpp
  stream.cpp
)
target_include_directories(net PUBLIC include)
target_link_libraries(net PUBLIC kapb PRIVATE call_schema wire_schema monocypher warnings)
if(WIN32)
  target_link_libraries(net PRIVATE bcrypt iphlpapi ws2_32)
endif()

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()

if(KAPC_BENCHMARKS)
  add_subdirectory(bench)
endif()
