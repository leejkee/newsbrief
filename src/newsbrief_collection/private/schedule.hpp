#pragma once
#include <newsbrief_store/newsbrief_store.hpp>

namespace brief::collection {
struct ScheduleDecision {
    ScheduleRun run;
    std::string slot;
    Number window_end, days;
};
std::optional<ScheduleDecision> decide_schedule(const ScheduleState& state, const std::string& expression, Number now);
}
