add_executable(app_tests main.cpp node_test.cpp page_test.cpp settings_test.cpp)
target_include_directories(app_tests PRIVATE ../../input)
target_link_libraries(app_tests PRIVATE ui warnings doctest::doctest)
add_test(NAME app COMMAND app_tests)
