add_executable(journal_tests main.cpp journal_test.cpp)
target_link_libraries(journal_tests PRIVATE journal warnings doctest::doctest)
add_test(NAME journal COMMAND journal_tests)
