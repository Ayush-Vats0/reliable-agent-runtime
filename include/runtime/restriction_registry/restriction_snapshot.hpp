#ifndef RESTRICTION_SNAPSHOT_HPP
#define RESTRICTION_SNAPSHOT_HPP

#include <cstdint>
#include <optional>
#include <string>

#include "runtime/common/time_point.hpp"
#include "runtime/restriction_registry/restriction_id.hpp"
#include "runtime/restriction_registry/restriction_type.hpp"
#include "runtime/restriction_registry/restriction_status.hpp"

namespace runtime
{

struct RestrictionSnapshot
{
    RestrictionId restriction_id;
    RestrictionType restriction_type;
    RestrictionStatus status;
    TimePoint created_at;
    std::optional<TimePoint> expires_at;
    std::uint64_t version;
    std::string activation_reason;
};

}

#endif

/*
The Registry owns its actual RestrictionRecord objects. A caller receives a detached copy of the information, not a reference or pointer to the internal record.

The snapshot is intentionally a plain data structure:
- No Registry mutation methods.
- No authorization logic.
- No lifecycle transition methods.
- No ownership of internal records.
A caller can modify its snapshot without modifying the Registry.
*/
