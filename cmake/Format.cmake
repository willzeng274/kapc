# cmake --build --preset debug --target format
find_program(CLANG_FORMAT clang-format)
if(CLANG_FORMAT)
  set(SOURCES)
  foreach(DIRECTORY kapb journal net video input clipboard sound desktop elements image behind attached shell session app kaplet agent)
    file(GLOB_RECURSE FOUND CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/${DIRECTORY}/*.[ch]pp"
         "${CMAKE_SOURCE_DIR}/${DIRECTORY}/*.mm")
    list(APPEND SOURCES ${FOUND})
  endforeach()
  add_custom_target(format COMMAND "${CLANG_FORMAT}" -i ${SOURCES})
  add_custom_target(check-format COMMAND "${CLANG_FORMAT}" --dry-run --Werror ${SOURCES})
endif()
