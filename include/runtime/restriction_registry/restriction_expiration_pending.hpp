#ifndef RESTRICTION_EXPIRATION_PENDING_HPP
#define RESTRICTION_EXPIRATION_PENDING_HPP

#include "runtime/common/event_id.hpp"
#include "runtime/restriction_registry/restriction_id.hpp"

namespace runtime
{

struct RestrictionExpirationPending
{
    RestrictionId restriction_id;
    EventId event_id;
};

} // namespace runtime

#endif
