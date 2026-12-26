add_executable(session_tests main.cpp screen_test.cpp)
target_link_libraries(session_tests PRIVATE session session_schema warnings doctest::doctest)
add_test(NAME session COMMAND session_tests)
