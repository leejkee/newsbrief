#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace brief::model {
struct Usage {
    std::int64_t input, output;
};
struct Reply {
    std::string diff;
    std::optional<Usage> usage;
    bool complete;
};
Reply request(const std::string& provider, const std::string& instruction,
              const std::vector<std::string>& draft, std::int64_t budget, std::int64_t output_limit,
              const std::function<void()>& before_send);
}
