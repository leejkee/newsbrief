find_package(pugixml CONFIG REQUIRED)
find_package(CURL REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(tomlplusplus CONFIG REQUIRED)

add_library(newsbrief_collection STATIC collection.cpp feed.cpp editor.cpp fetch.cpp schedule.cpp)
add_library(newsbrief::collection ALIAS newsbrief_collection)
target_compile_features(newsbrief_collection PUBLIC cxx_std_20)
target_include_directories(newsbrief_collection PUBLIC include PRIVATE private)
target_link_libraries(newsbrief_collection PRIVATE newsbrief::model newsbrief::store pugixml::pugixml
    CURL::libcurl OpenSSL::Crypto tomlplusplus::tomlplusplus)
