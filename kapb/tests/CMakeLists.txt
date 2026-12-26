kapb_schema_library(hello_schema hello.kapb)
kapb_schema_library(hello_next_schema hello_next.kapb)

add_executable(
  kapb_tests main.cpp bytes_test.cpp damage_test.cpp message_test.cpp parse_test.cpp version_test.cpp
)
target_link_libraries(
  kapb_tests PRIVATE hello_schema hello_next_schema kapb_schema warnings doctest::doctest
)
add_test(NAME kapb COMMAND kapb_tests)
add_test(
  NAME kapb_compare
  COMMAND kapbc compare "${CMAKE_CURRENT_SOURCE_DIR}/hello.kapb"
          "${CMAKE_CURRENT_SOURCE_DIR}/hello_next.kapb"
)
