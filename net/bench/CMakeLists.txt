add_executable(net_bench main.cpp)
target_link_libraries(net_bench PRIVATE net warnings)

add_executable(net_numbers numbers.cpp ../tests/network.cpp)
target_link_libraries(net_numbers PRIVATE world warnings)
