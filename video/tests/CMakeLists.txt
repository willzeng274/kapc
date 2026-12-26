add_executable(video_tests main.cpp codec_test.cpp screen_test.cpp sender_test.cpp)
target_link_libraries(video_tests PRIVATE video warnings doctest::doctest)
add_test(NAME video COMMAND video_tests)
