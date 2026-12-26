add_executable(net_tests main.cpp handshake_test.cpp link_test.cpp network.cpp rate_test.cpp stream_test.cpp)
target_include_directories(net_tests PRIVATE ..)
target_link_libraries(net_tests PRIVATE net warnings doctest::doctest)
add_test(NAME net COMMAND net_tests)
