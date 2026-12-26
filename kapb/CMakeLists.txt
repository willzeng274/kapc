add_library(kapb INTERFACE)
target_include_directories(kapb INTERFACE include)
target_compile_features(kapb INTERFACE cxx_std_20)

add_subdirectory(compiler)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
