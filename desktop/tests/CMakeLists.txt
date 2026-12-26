add_executable(desktop_tests main.cpp desktop_test.cpp)
target_link_libraries(desktop_tests PRIVATE desktop warnings doctest::doctest)
add_test(NAME desktop COMMAND desktop_tests)
