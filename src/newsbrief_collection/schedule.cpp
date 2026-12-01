#include "schedule.hpp"
#include <chrono>
#include <sstream>

namespace brief::collection {
std::optional<ScheduleDecision> decide_schedule(const ScheduleState& state,const std::string& expression,Number now) {
    using namespace std::chrono;
    int minute, hour;
    std::string day, month, weekday_field;
    std::istringstream schedule(expression);
    if (!(schedule >> minute >> hour >> day >> month >> weekday_field))
        throw std::runtime_error("invalid stored schedule");
    const auto shanghai=hours{8};
    const sys_seconds local{seconds{now}+shanghai};
    const auto today=floor<days>(local);
    auto due=today+hours{hour}+minutes{minute};
    const bool weekly=weekday_field!="*";
    if (weekly) {
        const auto current=static_cast<int>(weekday{today}.c_encoding());
        const auto target=std::stoi(weekday_field);
        due-=days{(current-target+7)%7};
    }
    const auto period=weekly ? days{7} : days{1};
    if (due>local) due-=period;
    const Number slot_at=duration_cast<seconds>((due-shanghai).time_since_epoch()).count();
    const ScheduleRun run{state.generation,slot_at};
    if (state.check==ScheduleCheck::regular) {
        if (state.through && slot_at<=*state.through) return {};
        return ScheduleDecision{run,"schedule-"+std::to_string(slot_at),slot_at,period.count()};
    }
    if (state.check==ScheduleCheck::activation && state.last_collection &&
        *state.last_collection<=now && *state.last_collection>=now-duration_cast<seconds>(period).count()) {
        return ScheduleDecision{run,{},now,period.count()};
    }
    const auto prefix=state.check==ScheduleCheck::resume ? "resume-" : "activation-";
    return ScheduleDecision{run,prefix+std::to_string(state.generation),now,period.count()};
}
}
