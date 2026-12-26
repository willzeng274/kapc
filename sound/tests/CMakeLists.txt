add_executable(sound_tests main.cpp stream_test.cpp)
target_link_libraries(sound_tests PRIVATE sound warnings doctest::doctest)
add_test(NAME sound COMMAND sound_tests)
