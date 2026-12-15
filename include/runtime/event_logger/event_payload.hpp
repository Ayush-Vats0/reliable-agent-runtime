#ifndef EVENT_PAYLOAD_HPP
#define EVENT_PAYLOAD_HPP

#include "runtime/restriction_registry/restriction_registered_event.hpp"
#include "runtime/restriction_registry/restriction_released_event.hpp"
#include "runtime/restriction_registry/restriction_expired_event.hpp"
#include "runtime/event_logger/execution_authorization_intent_event.hpp"
#include "runtime/event_logger/late_resolution_warning_event.hpp"
#include "runtime/event_logger/operation_attempt_disposition_event.hpp"
#include <variant>

namespace runtime
{

using EventPayload = std::variant<
    RestrictionRegisteredEvent,
    RestrictionReleasedEvent,
    RestrictionExpiredEvent,
    ExecutionAuthorizationIntentEvent,
    LateResolutionWarningEvent,
    OperationAttemptDispositionEvent>;

} // namespace runtime

#endif // EVENT_PAYLOAD_HPP
