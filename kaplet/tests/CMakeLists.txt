add_executable(kaplet_tests main.cpp conversation_test.cpp update_test.cpp)
target_link_libraries(kaplet_tests PRIVATE kaplet_core machine monocypher warnings)
add_test(NAME kaplet COMMAND kaplet_tests)
