#ifndef RESTRICTION_EXPIRED_EVENT_HPP
#define RESTRICTION_EXPIRED_EVENT_HPP

#include "runtime/restriction_registry/restriction_id.hpp"
#include "runtime/restriction_registry/restriction_type.hpp"
#include "runtime/restriction_registry/restriction_status.hpp"
#include "runtime/common/time_point.hpp"

#include <cstdint>

namespace runtime
{

struct RestrictionExpiredEvent
{
    RestrictionId restriction_id;
    RestrictionType restriction_type;
    RestrictionStatus previous_status;
    RestrictionStatus new_status;
    std::uint64_t previous_version;
    std::uint64_t new_version;
    TimePoint expires_at;
};

} // namespace runtime

#endif
