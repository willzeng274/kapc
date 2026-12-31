add_executable(video_bench main.cpp)
target_link_libraries(video_bench PRIVATE video warnings)

add_executable(video_numbers sender.cpp)
target_link_libraries(video_numbers PRIVATE video warnings)
