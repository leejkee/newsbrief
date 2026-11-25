add_executable(offline offline.cpp)
target_link_libraries(offline PRIVATE newsbrief::store newsbrief::api)
add_test(NAME offline COMMAND offline)
