cmake_minimum_required(VERSION 3.20)
project(newsbrief LANGUAGES CXX)
set(CMAKE_CXX_EXTENSIONS OFF)

add_subdirectory(src/newsbrief_store)
add_subdirectory(src/newsbrief_api)
add_subdirectory(src/newsbrief_model)
add_subdirectory(src/newsbrief_collection)
add_subdirectory(src/cli)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
