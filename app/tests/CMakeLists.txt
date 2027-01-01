add_library(machine STATIC machine.cpp)
target_include_directories(machine PUBLIC .)
target_link_libraries(machine PUBLIC core world PRIVATE warnings)

add_executable(
  app_tests
  main.cpp
  here_test.cpp
  node_test.cpp
  node_thread_test.cpp
  person.cpp
  requests_test.cpp
  run_test.cpp
  settings_test.cpp
  trouble_test.cpp
  shortcuts_test.cpp
  ui_test.cpp
  view_test.cpp
)
if(NOT WIN32)
  target_sources(app_tests PRIVATE phones_test.cpp)
  target_compile_definitions(
    app_tests PRIVATE FAKE_PHONE="${CMAKE_SOURCE_DIR}/attached/tests/fake.sh"
  )
endif()
find_package(Qt6 REQUIRED COMPONENTS Test)
target_include_directories(app_tests PRIVATE ..)
target_link_libraries(app_tests PRIVATE ui uiplugin viewplugin machine warnings Qt6::Gui Qt6::Test)
add_test(NAME app COMMAND app_tests)
if(NOT WIN32) # The path would have a colon, which Qt takes for the end of it.
  set_tests_properties(
    app PROPERTIES ENVIRONMENT
                   "QT_QPA_PLATFORM=offscreen:configfile=${CMAKE_CURRENT_SOURCE_DIR}/screens.json"
  )
endif()
# Runs for as long as someone wants, best with a preset that sanitizes.
add_executable(chaos chaos.cpp doctest.cpp)
target_link_libraries(chaos PRIVATE machine warnings)
add_test(NAME chaos COMMAND chaos)
add_test(
  NAME app_reads_older_files
  COMMAND kapbc compare "${CMAKE_CURRENT_SOURCE_DIR}/stored_first.kapb"
          "${CMAKE_CURRENT_SOURCE_DIR}/../stored.kapb"
)
