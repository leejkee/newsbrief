#pragma once
#include <nlohmann/json.hpp>
#include <filesystem>
#include <optional>
#include <stdexcept>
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
enum class FeedAction { add, remove };
enum class ScheduleCheck { regular = 0, activation = 1, resume = 2 };
struct ScheduleState {
    std::string config;
    bool enabled, blocked;
    ScheduleCheck check;
    Number generation;
    std::optional<Number> last_collection, through;
};
struct ScheduleRun {
    Number generation, through;
};
class ScheduleChanged : public std::runtime_error {
public:
    ScheduleChanged() : std::runtime_error("topic schedule changed") {}
};
class Store {
    sqlite3* db_;
    void require_schedule(const std::string& id, Number generation);
    void advance_schedule(const std::string& id, ScheduleRun run);
public:
    explicit Store(const Path& path, bool readonly = false);
    ~Store();
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;
    std::string add(const Path& config);
    std::string config(const std::string& id);
    void reload(const Path& directory);
    std::vector<std::string> feeds(const std::string& id);
    bool change_feed(const std::string& id, const std::string& url, FeedAction action);
    Json topics(bool status = false);
    bool exists(const std::string& id);
    Json issues(const std::string& id);
    Json issue(const std::string& id, Number number = 0);
    Number publish(const std::string& id, const std::string& slot, Number timestamp, const std::string& markdown);
    bool seen(const std::string& id, const ItemKey& key);
    void require_active(const std::string& id);
    ScheduleState schedule_state(const std::string& id);
    void set_enabled(const std::string& id, bool enabled);
    void wait_for_next_slot(const std::string& id, ScheduleRun run);
    void start_model(const std::string& id, const std::string& slot, const std::string& provider,
                     std::optional<ScheduleRun> schedule = {});
    void record_usage(const std::string& id, const std::string& slot, Number input, Number output);
    void block(const std::string& id, const std::string& reason);
    void resume(const std::string& id, bool request_collection = true);
    Number finish_collection(const std::string& id, const std::string& slot, Number timestamp,
                             const std::string& markdown, const std::vector<ItemKey>& processed,
                             bool collected, std::optional<ScheduleRun> schedule = {});
    void cleanup(Number timestamp);
};
}
