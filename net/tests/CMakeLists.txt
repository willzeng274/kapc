find_package(Threads REQUIRED)

add_executable(
  net_tests
  main.cpp
  endpoint_test.cpp
  handshake_test.cpp
  link_test.cpp
  network.cpp
  pairing_test.cpp
  rate_test.cpp
  stream_test.cpp
)
target_include_directories(net_tests PRIVATE ..)
target_link_libraries(net_tests PRIVATE net warnings doctest::doctest Threads::Threads)
add_test(NAME net COMMAND net_tests)
