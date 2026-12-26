include(Monocypher)

kapb_schema_library(wire_schema wire.kapb)

add_library(net STATIC arrivals.cpp crypto.cpp handshake.cpp link.cpp ranges.cpp rate.cpp stream.cpp)
target_include_directories(net PUBLIC include)
target_link_libraries(net PUBLIC kapb PRIVATE wire_schema monocypher warnings)
if(WIN32)
  target_link_libraries(net PRIVATE bcrypt)
endif()

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
