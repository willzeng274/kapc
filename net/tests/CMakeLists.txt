add_executable(net_tests main.cpp handshake_test.cpp)
target_link_libraries(net_tests PRIVATE net warnings doctest::doctest)
add_test(NAME net COMMAND net_tests)
