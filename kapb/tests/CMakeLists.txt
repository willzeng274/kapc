add_executable(kapb_tests main.cpp bytes_test.cpp message_test.cpp parse_test.cpp)
target_link_libraries(kapb_tests PRIVATE kapb kapb_schema warnings doctest::doctest)
add_test(NAME kapb COMMAND kapb_tests)
