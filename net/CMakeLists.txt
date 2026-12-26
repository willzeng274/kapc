include(Monocypher)

add_library(net STATIC crypto.cpp handshake.cpp ranges.cpp stream.cpp)
target_include_directories(net PUBLIC include)
target_link_libraries(net PUBLIC kapb PRIVATE monocypher warnings)
if(WIN32)
  target_link_libraries(net PRIVATE bcrypt)
endif()

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
