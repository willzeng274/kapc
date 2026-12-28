# What happened, for whoever looks for the reason of a problem later.
add_library(journal STATIC build.cpp journal.cpp)
target_include_directories(journal PUBLIC include)
target_link_libraries(journal PRIVATE warnings)

set(COMMIT_HEADER "${CMAKE_CURRENT_BINARY_DIR}/commit/commit.hpp")
add_custom_target(
  commit
  BYPRODUCTS "${COMMIT_HEADER}"
  COMMAND "${CMAKE_COMMAND}" -D "SOURCE=${CMAKE_SOURCE_DIR}" -D "OUTPUT=${COMMIT_HEADER}" -P
          "${CMAKE_SOURCE_DIR}/cmake/Commit.cmake"
  VERBATIM
)
add_dependencies(journal commit)
target_include_directories(journal PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/commit")

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
