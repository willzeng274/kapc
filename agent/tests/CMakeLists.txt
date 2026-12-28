add_executable(agent_tests main.cpp keys_test.cpp outline_test.cpp server_test.cpp)
target_include_directories(agent_tests PRIVATE ../../input)
target_link_libraries(agent_tests PRIVATE agent_core warnings doctest::doctest)
add_test(NAME agent COMMAND agent_tests)
