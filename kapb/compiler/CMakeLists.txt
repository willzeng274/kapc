add_library(kapb_schema OBJECT parse.cpp)
target_include_directories(kapb_schema PUBLIC .)
target_link_libraries(kapb_schema PUBLIC kapb PRIVATE warnings)
