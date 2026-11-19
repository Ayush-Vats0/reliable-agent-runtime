#ifndef RESTRICTION_EXPIRATION_FAILURE_HPP
#define RESTRICTION_EXPIRATION_FAILURE_HPP

#include "runtime/common/event_id.hpp"
#include "runtime/restriction_registry/restriction_id.hpp"
#include "runtime/restriction_registry/event_append_result.hpp"

namespace runtime
{

struct RestrictionExpirationFailure
{
    RestrictionId restriction_id;
    EventId event_id;
    EventAppendResult append_result;
};

} // namespace runtime

#endif
