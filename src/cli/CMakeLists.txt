add_executable(newsbrief main.cpp)
target_link_libraries(newsbrief PRIVATE newsbrief::collection newsbrief::store newsbrief::api)
set_target_properties(newsbrief PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
