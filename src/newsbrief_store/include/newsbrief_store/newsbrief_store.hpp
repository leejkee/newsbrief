#pragma once
#include <nlohmann/json.hpp>
#include <filesystem>
#include <string>
#include <vector>
#include <cstdint>

struct sqlite3;

namespace brief {
using Json = nlohmann::json;
using Path = std::filesystem::path;
using Number = std::int64_t;
struct ItemKey {
    std::string source;
    std::string hash;
};
class Store {
    sqlite3* db_;
public:
    explicit Store(const Path& path, bool readonly = false);
    ~Store();
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;
    std::string add(const Path& config);
    std::string config(const std::string& id);
    void reload(const Path& directory);
    Json topics(bool status = false);
    bool exists(const std::string& id);
    Json issues(const std::string& id);
    Json issue(const std::string& id, Number number = 0);
    Number publish(const std::string& id, const std::string& slot, Number timestamp, const std::string& markdown);
    bool seen(const std::string& id, const ItemKey& key);
    void require_active(const std::string& id);
    void start_model(const std::string& id, const std::string& slot, const std::string& provider);
    void record_usage(const std::string& id, const std::string& slot, Number input, Number output);
    void block(const std::string& id, const std::string& reason);
    void resume(const std::string& id);
    Number finish_collection(const std::string& id, const std::string& slot, Number timestamp,
                             const std::string& markdown, const std::vector<ItemKey>& processed,
                             bool collected);
    void cleanup(Number timestamp);
};
}
