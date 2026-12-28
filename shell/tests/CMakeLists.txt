add_executable(shell_tests command_test.cpp main.cpp)
target_link_libraries(shell_tests PRIVATE shell doctest::doctest warnings)
add_test(NAME shell COMMAND shell_tests)
