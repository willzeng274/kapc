# Pictures as models get them.
include(StbImageWrite)

add_library(image STATIC image.cpp)
target_include_directories(image PUBLIC include)
target_link_libraries(image PUBLIC video PRIVATE stb_image_write warnings)
