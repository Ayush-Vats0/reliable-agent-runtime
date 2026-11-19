#ifndef RESTRICTION_RELEASED_EVENT_HPP
#define RESTRICTION_RELEASED_EVENT_HPP

#include "runtime/restriction_registry/restriction_id.hpp"
#include "runtime/restriction_registry/restriction_type.hpp"
#include "runtime/restriction_registry/restriction_status.hpp"

#include <cstdint>
#include <string>

namespace runtime
{

struct RestrictionReleasedEvent
{
    RestrictionId restriction_id;
    RestrictionType restriction_type;
    RestrictionStatus previous_status;
    RestrictionStatus new_status;
    std::uint64_t previous_version;
    std::uint64_t new_version;
    std::string release_reason;
};

} // namespace runtime

#endif
