find_package(PkgConfig REQUIRED)
pkg_check_modules(HTTP REQUIRED IMPORTED_TARGET cpp-httplib)

add_library(newsbrief_api STATIC api.cpp include/newsbrief_api/newsbrief_api.hpp)
add_library(newsbrief::api ALIAS newsbrief_api)
target_compile_features(newsbrief_api PUBLIC cxx_std_20)
target_include_directories(newsbrief_api PUBLIC include)
target_link_libraries(newsbrief_api PUBLIC PkgConfig::HTTP PRIVATE newsbrief::store)
