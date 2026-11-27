#ifndef EVENT_PAYLOAD_HPP
#define EVENT_PAYLOAD_HPP

#include "runtime/restriction_registry/restriction_registered_event.hpp"
#include "runtime/restriction_registry/restriction_released_event.hpp"
#include "runtime/restriction_registry/restriction_expired_event.hpp"

#include <variant>

namespace runtime
{

using EventPayload = std::variant<RestrictionRegisteredEvent, RestrictionReleasedEvent, RestrictionExpiredEvent>;

} // namespace runtime

#endif // EVENT_PAYLOAD_HPP
