add_executable(sound_tests main.cpp call_test.cpp loop_test.cpp stream_test.cpp)
target_include_directories(sound_tests PRIVATE ..)
target_link_libraries(sound_tests PRIVATE sound warnings doctest::doctest)
add_test(NAME sound COMMAND sound_tests)
