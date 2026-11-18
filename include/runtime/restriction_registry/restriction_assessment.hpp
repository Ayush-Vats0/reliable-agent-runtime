#ifndef RESTRICTION_ASSESSMENT_HPP
#define RESTRICTION_ASSESSMENT_HPP

#include <optional>
#include <vector>

#include "runtime/common/time_point.hpp"
#include "runtime/restriction_registry/restriction_info.hpp"

namespace runtime
{

struct RestrictionAssessment
{
    bool eligible;
    std::vector<RestrictionInfo> active_restrictions;
    std::optional<TimePoint> next_reassessment_at;
};

}

#endif

/*
eligible == true means the request may proceed to Admission Control. It does not authorize execution.

next_reassessment_at is the earliest known deterministic future reassessment boundary. It is not a promise that the request will become eligible at that time.
*/
