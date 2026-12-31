include(Monocypher)
include(Plum)
find_package(Threads REQUIRED)

kapb_schema_library(call_schema call.kapb)
kapb_schema_library(wire_schema wire.kapb)

add_library(
  net STATIC
  address.cpp
  arrivals.cpp
  crypto.cpp
  $<IF:$<BOOL:${WIN32}>,download_windows.cpp,download_curl.cpp>
  endpoint.cpp
  handshake.cpp
  link.cpp
  loopback.cpp
  outside_wire.cpp
  pairing.cpp
  paths.cpp
  ranges.cpp
  relay_wire.cpp
  repair.cpp
  rate.cpp
  trial.cpp
  socket.cpp
  stream.cpp
  tailnet_wire.cpp
  $<IF:$<BOOL:${WIN32}>,tunnel_windows.cpp,tunnel_curl.cpp>
)
target_include_directories(net PUBLIC include)
target_link_libraries(net PUBLIC kapb PRIVATE call_schema wire_schema journal monocypher plum Threads::Threads warnings)
if(WIN32)
  target_link_libraries(net PRIVATE bcrypt iphlpapi urlmon wininet winhttp ws2_32)
else()
  find_package(CURL REQUIRED)
  target_link_libraries(net PRIVATE CURL::libcurl)
endif()

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()

if(KAPC_BENCHMARKS)
  add_subdirectory(bench)
endif()
