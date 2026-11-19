#ifndef RESTRICTION_REGISTRY_EVENT_HPP
#define RESTRICTION_REGISTRY_EVENT_HPP

#include "runtime/common/event_id.hpp"
#include "runtime/common/time_point.hpp"

#include "runtime/restriction_registry/restriction_registered_event.hpp"
#include "runtime/restriction_registry/restriction_released_event.hpp"
#include "runtime/restriction_registry/restriction_expired_event.hpp"

#include <variant>

namespace runtime
{

using RestrictionRegistryEventPayload = std::variant<
    RestrictionRegisteredEvent,
    RestrictionReleasedEvent,
    RestrictionExpiredEvent>;

struct RestrictionRegistryEvent
{
    EventId event_id;
    TimePoint timestamp;
    RestrictionRegistryEventPayload payload;
};

} // namespace runtime

#endif
