add_executable(app_tests main.cpp machine.cpp node_test.cpp node_thread_test.cpp settings_test.cpp shortcuts_test.cpp)
target_include_directories(app_tests PRIVATE ../../input)
target_link_libraries(app_tests PRIVATE core world warnings)
add_test(NAME app COMMAND app_tests)
