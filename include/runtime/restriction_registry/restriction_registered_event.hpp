#ifndef RESTRICTION_REGISTERED_EVENT_HPP
#define RESTRICTION_REGISTERED_EVENT_HPP

#include "runtime/restriction_registry/restriction_id.hpp"
#include "runtime/restriction_registry/restriction_type.hpp"
#include "runtime/restriction_registry/restriction_status.hpp"
#include "runtime/common/time_point.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace runtime
{

struct RestrictionRegisteredEvent
{
    RestrictionId restriction_id;
    RestrictionType restriction_type;
    RestrictionStatus new_status;
    std::uint64_t new_version;
    std::optional<TimePoint> expires_at;
    std::string activation_reason;
};

} // namespace runtime

#endif
