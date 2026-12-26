# cmake --build --preset debug --target format
find_program(CLANG_FORMAT clang-format)
if(CLANG_FORMAT)
  file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/kapb/*.[ch]pp"
       "${CMAKE_SOURCE_DIR}/net/*.[ch]pp")
  add_custom_target(format COMMAND "${CLANG_FORMAT}" -i ${SOURCES})
  add_custom_target(check-format COMMAND "${CLANG_FORMAT}" --dry-run --Werror ${SOURCES})
endif()
