add_executable(kapb_tests main.cpp bytes_test.cpp)
target_link_libraries(kapb_tests PRIVATE kapb warnings doctest::doctest)
add_test(NAME kapb COMMAND kapb_tests)
