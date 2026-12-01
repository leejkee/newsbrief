#pragma once
#include <filesystem>

enum class RunMode { debug, release };
RunMode run_mode();
std::filesystem::path prepare_topic_config(RunMode mode);
