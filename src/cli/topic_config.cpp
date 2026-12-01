#include "topic_config.hpp"
#include "topic_example.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>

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

RunMode run_mode() {
    const char* setting = std::getenv("NEWSBRIEF_MODE");
    if (!setting || std::string_view(setting)=="debug") return RunMode::debug;
    if (std::string_view(setting)=="release") return RunMode::release;
    throw std::runtime_error("NEWSBRIEF_MODE must be debug or release");
}

fs::path prepare_topic_config(RunMode mode) {
    if (mode==RunMode::release) {
        const char* configured = std::getenv("NEWSBRIEF_CONFIG_DIR");
        const fs::path directory = configured ? configured : "/etc/newsbrief";
        if (!directory.is_absolute())
            throw std::runtime_error("NEWSBRIEF_CONFIG_DIR must be an absolute path in release mode");
        const auto local=directory/"topic.local.toml";
        std::error_code status_error;
        if (!fs::is_regular_file(local,status_error) || !std::ifstream(local))
            throw std::runtime_error("release config missing or unreadable: "+local.string()+
                                     "; install it with deploy/install.sh or restore the existing config");
        return local;
    }

    const fs::path local = "topic.local.toml";
    if (fs::symlink_status(local).type()!=fs::file_type::not_found) return local;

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
    if (error==std::errc::file_exists) return local;
    if (error) throw fs::filesystem_error("cannot create topic config",local,error);
    std::cerr << "Created topic.local.toml. Edit it, then run newsbrief topic add topic.local.toml.\n";
    return local;
}
