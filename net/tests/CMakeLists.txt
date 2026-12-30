find_package(Threads REQUIRED)

# A network that is not real, also for the tests of what is built on this one.
add_library(world STATIC cable.cpp world.cpp)
target_include_directories(world PUBLIC .)
target_link_libraries(world PUBLIC net doctest::doctest PRIVATE warnings)

add_executable(
  net_tests
  main.cpp
  endpoint_test.cpp
  handshake_test.cpp
  link_test.cpp
  loopback_test.cpp
  stuck_test.cpp
  network.cpp
  pairing_test.cpp
  paths_test.cpp
  rate_test.cpp
  relay_wire_test.cpp
  repair_test.cpp
  stream_test.cpp
  tailnet_wire_test.cpp
)
target_include_directories(net_tests PRIVATE ..)
target_link_libraries(net_tests PRIVATE world warnings Threads::Threads)
add_test(NAME net COMMAND net_tests)
