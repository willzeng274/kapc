add_executable(session_tests main.cpp chat_test.cpp clipboard_test.cpp control_test.cpp courtesy_test.cpp elements_test.cpp file_test.cpp invitation_test.cpp meeting_test.cpp pointer_test.cpp ports_test.cpp rights_test.cpp screen_test.cpp session_test.cpp sound_test.cpp)
target_include_directories(session_tests PRIVATE ../../input)
target_link_libraries(session_tests PRIVATE session session_schema warnings doctest::doctest)
add_test(NAME session COMMAND session_tests)
