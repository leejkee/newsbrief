#include "topic_config.hpp"
#include "topic_example.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
namespace fs = std::filesystem;

class StagingDirectory {
public:
    StagingDirectory() {
        char pattern[] = ".newsbrief-topic-XXXXXX";
        if (!mkdtemp(pattern)) throw std::runtime_error("cannot stage topic.local.toml in the current directory");
        path = pattern;
    }
    ~StagingDirectory() {
        std::error_code ignored;
        fs::remove_all(path,ignored);
    }
    StagingDirectory(const StagingDirectory&) = delete;
    StagingDirectory& operator=(const StagingDirectory&) = delete;
    fs::path path;
};
}

void prepare_topic_config() {
    const fs::path local = "topic.local.toml";
    if (fs::symlink_status(local).type()!=fs::file_type::not_found) return;

    StagingDirectory staging;
    const auto staged_file = staging.path/local;
    const fs::path example = "topic.example.toml";
    if (fs::exists(example)) {
        fs::copy_file(example,staged_file);
    } else {
        std::ofstream output;
        output.exceptions(std::ios::failbit | std::ios::badbit);
        output.open(staged_file,std::ios::binary);
        output << topic_example;
        output.close();
    }

    // Publish the complete file atomically, even if serve and tick start together.
    std::error_code error;
    fs::create_hard_link(staged_file,local,error);
    if (error==std::errc::file_exists) return;
    if (error) throw fs::filesystem_error("cannot create topic config",local,error);
    std::cerr << "Created topic.local.toml. Edit it, then run newsbrief topic add topic.local.toml.\n";
}
