# Link this to every target we write, so warnings stop the build.
add_library(warnings INTERFACE)
if(MSVC)
  target_compile_options(warnings INTERFACE /W4 /WX /permissive- /utf-8)
else()
  target_compile_options(warnings INTERFACE -Wall -Wextra -Wconversion -Wshadow -Werror)
endif()
# When GCC optimizes, it finds these in its own std::vector where nothing is wrong.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  target_compile_options(warnings INTERFACE -Wno-free-nonheap-object -Wno-maybe-uninitialized)
endif()
