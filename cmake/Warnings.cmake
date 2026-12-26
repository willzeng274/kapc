# Link this to every target we write, so warnings stop the build.
add_library(warnings INTERFACE)
if(MSVC)
  target_compile_options(warnings INTERFACE /W4 /WX /permissive- /utf-8)
else()
  target_compile_options(warnings INTERFACE -Wall -Wextra -Wconversion -Wshadow -Werror)
endif()
