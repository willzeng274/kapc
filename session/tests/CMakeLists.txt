add_executable(session_tests main.cpp control_test.cpp screen_test.cpp)
target_include_directories(session_tests PRIVATE ../../input)
target_link_libraries(session_tests PRIVATE session session_schema warnings doctest::doctest)
add_test(NAME session COMMAND session_tests)
