# What happened, for whoever looks for the reason of a problem later.
add_library(journal STATIC journal.cpp)
target_include_directories(journal PUBLIC include)
target_link_libraries(journal PRIVATE warnings)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
