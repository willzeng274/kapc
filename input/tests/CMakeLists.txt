add_executable(input_tests main.cpp injector_test.cpp keys_test.cpp)
target_include_directories(input_tests PRIVATE ..)
target_link_libraries(input_tests PRIVATE input warnings doctest::doctest)
add_test(NAME input COMMAND input_tests)
