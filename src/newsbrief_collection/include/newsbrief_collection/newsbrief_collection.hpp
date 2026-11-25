#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace brief {
// Returns the published issue number, or zero for a successful empty collection.
std::int64_t collect_model(const std::filesystem::path& database, const std::string& topic,
                           const std::string& provider, const std::vector<std::filesystem::path>& feed_files);
std::int64_t collect_offline(const std::filesystem::path& database, const std::string& topic,
                             const std::filesystem::path& model_diff,
                             const std::vector<std::filesystem::path>& feed_files);
}
