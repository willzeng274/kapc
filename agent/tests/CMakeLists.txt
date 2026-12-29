add_executable(agent_tests main.cpp keys_test.cpp outline_test.cpp server_test.cpp)
target_include_directories(agent_tests PRIVATE ../../input)
target_link_libraries(agent_tests PRIVATE agent_core warnings doctest::doctest)
add_test(NAME agent COMMAND agent_tests)
# They start many agents, which have no business at the real relay.
set_tests_properties(agent PROPERTIES ENVIRONMENT "KAPC_RELAY=http://127.0.0.1:9/")
