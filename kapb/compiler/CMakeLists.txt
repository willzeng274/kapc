add_library(kapb_schema OBJECT parse.cpp generate.cpp compare.cpp)
target_include_directories(kapb_schema PUBLIC .)
target_link_libraries(kapb_schema PUBLIC kapb PRIVATE warnings)

add_executable(kapbc main.cpp)
target_link_libraries(kapbc PRIVATE kapb_schema warnings)

# kapb_schema_library(<target> <schema.kapb>)
#
# Makes a library to link to. The header is named after the schema, so
# hello.kapb is included as <hello.hpp>.
function(kapb_schema_library TARGET SCHEMA)
  cmake_path(ABSOLUTE_PATH SCHEMA)
  cmake_path(GET SCHEMA STEM NAME)
  set(FOLDER "${CMAKE_CURRENT_BINARY_DIR}/${TARGET}")
  set(HEADER "${FOLDER}/${NAME}.hpp")
  file(MAKE_DIRECTORY "${FOLDER}")
  add_custom_command(
    OUTPUT "${HEADER}"
    COMMAND kapbc "${SCHEMA}" "${HEADER}"
    DEPENDS kapbc "${SCHEMA}"
    VERBATIM
  )
  add_custom_target(${TARGET}_header DEPENDS "${HEADER}")
  add_library(${TARGET} INTERFACE)
  add_dependencies(${TARGET} ${TARGET}_header)
  target_include_directories(${TARGET} INTERFACE "${FOLDER}")
  target_link_libraries(${TARGET} INTERFACE kapb)
endfunction()
