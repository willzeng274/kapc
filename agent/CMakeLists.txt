# Lets an agent use the devices of a person, as an MCP server.
include(Json)
include(StbImageWrite)

add_library(agent_core STATIC answers.cpp calls.cpp devices.cpp given.cpp image.cpp keys.cpp outline.cpp secrets.cpp server.cpp tools.cpp)
target_include_directories(agent_core PUBLIC .)
target_compile_definitions(agent_core PRIVATE KAPC_VERSION="${PROJECT_VERSION}")
target_link_libraries(
  agent_core PUBLIC core nlohmann_json::nlohmann_json PRIVATE stb_image_write warnings
)

add_executable(kapc-agent main.cpp)
target_link_libraries(kapc-agent PRIVATE agent_core warnings)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
