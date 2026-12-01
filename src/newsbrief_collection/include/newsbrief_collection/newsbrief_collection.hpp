#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace brief {
struct TickFailure {
    std::string topic_id, reason;
};
struct TickResult {
    std::size_t published = 0, empty = 0, skipped = 0;
    std::vector<TickFailure> failures;
};
std::size_t check_feed(const std::string& url);
enum class TopicAction { enable, disable, resume, resume_deferred };
TickResult tick(const std::filesystem::path& database, const std::string& default_provider, std::int64_t now);
std::optional<std::int64_t> change_topic(const std::filesystem::path& database, const std::string& topic,
                                         TopicAction action, const std::string& default_provider, std::int64_t now);

// Returns the published issue number, or zero for a successful empty collection.
std::int64_t collect_model(const std::filesystem::path& database, const std::string& topic,
                           const std::string& provider, const std::vector<std::filesystem::path>& feed_files);
std::int64_t collect_offline(const std::filesystem::path& database, const std::string& topic,
                             const std::filesystem::path& model_diff,
                             const std::vector<std::filesystem::path>& feed_files);
}
