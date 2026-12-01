set(topic_example "${PROJECT_SOURCE_DIR}/topic.example.toml")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${topic_example}")
file(READ "${topic_example}" NEWSBRIEF_TOPIC_EXAMPLE)
configure_file(topic_example.hpp.in topic_example.hpp @ONLY)

add_executable(newsbrief main.cpp topic_config.cpp)
target_include_directories(newsbrief PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(newsbrief PRIVATE newsbrief::collection newsbrief::store newsbrief::api)
set_target_properties(newsbrief PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
