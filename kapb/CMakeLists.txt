add_library(kapb INTERFACE)
target_include_directories(kapb INTERFACE include)

add_subdirectory(compiler)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()

option(KAPC_BENCHMARKS "Build the benchmarks, which download what they compare with")
if(KAPC_BENCHMARKS)
  add_subdirectory(bench)
endif()
