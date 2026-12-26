add_executable(video_tests main.cpp codec_test.cpp screen_test.cpp sender_test.cpp)
target_link_libraries(video_tests PRIVATE video warnings doctest::doctest)
add_test(NAME video COMMAND video_tests)
if(WIN32)
  add_custom_command(
    TARGET video_tests POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different "${FFMPEG_DLLS}"
            "$<TARGET_FILE_DIR:video_tests>"
  )
endif()
