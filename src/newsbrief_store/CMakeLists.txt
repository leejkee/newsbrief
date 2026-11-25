find_package(SQLite3 REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(tomlplusplus CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

add_library(newsbrief_store STATIC
    store.cpp
    private/sqlite.hpp
    include/newsbrief_store/newsbrief_store.hpp
)
add_library(newsbrief::store ALIAS newsbrief_store)
target_compile_features(newsbrief_store PUBLIC cxx_std_20)
target_include_directories(newsbrief_store PUBLIC include PRIVATE private)
target_link_libraries(newsbrief_store
    PUBLIC nlohmann_json::nlohmann_json
    PRIVATE SQLite::SQLite3 OpenSSL::Crypto tomlplusplus::tomlplusplus
)
