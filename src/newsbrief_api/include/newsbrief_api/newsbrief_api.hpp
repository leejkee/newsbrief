#pragma once
#include <filesystem>
#include <httplib.h>

namespace brief {
void routes(httplib::Server& server, const std::filesystem::path& db);
}
