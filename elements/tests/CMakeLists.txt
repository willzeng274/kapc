add_executable(elements_tests main.cpp ids_test.cpp)
if(APPLE)
  target_sources(elements_tests PRIVATE own_test_apple.mm)
  set_source_files_properties(own_test_apple.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
endif()
target_include_directories(elements_tests PRIVATE ..)
target_link_libraries(elements_tests PRIVATE elements warnings doctest::doctest)
add_test(NAME elements COMMAND elements_tests)

# Not a test: says what is in the windows of this computer.
add_executable(elements_show show.cpp)
target_link_libraries(elements_show PRIVATE elements warnings)
