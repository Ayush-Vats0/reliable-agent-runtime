#include "runtime/event_logger/event_data_comparison.hpp"
#include "runtime/event_logger/late_resolution_warning_event.hpp"
#include "runtime/restriction_registry/restriction_registered_event.hpp"
#include "runtime/restriction_registry/restriction_released_event.hpp"
#include "runtime/restriction_registry/restriction_expired_event.hpp"
#include "runtime/event_logger/execution_authorization_intent_event.hpp"
#include "runtime/event_logger/operation_attempt_disposition_event.hpp"

namespace runtime
{

namespace
{

bool registeredEventEquals(const RestrictionRegisteredEvent& lhs, const RestrictionRegisteredEvent& rhs)
{
    return lhs.restriction_id == rhs.restriction_id
        && lhs.restriction_type == rhs.restriction_type
        && lhs.new_status == rhs.new_status
        && lhs.new_version == rhs.new_version
        && lhs.expires_at == rhs.expires_at
        && lhs.activation_reason == rhs.activation_reason;
}

bool releasedEventEquals(const RestrictionReleasedEvent& lhs, const RestrictionReleasedEvent& rhs)
{
    return lhs.restriction_id == rhs.restriction_id
        && lhs.restriction_type == rhs.restriction_type
        && lhs.previous_status == rhs.previous_status
        && lhs.new_status == rhs.new_status
        && lhs.previous_version == rhs.previous_version
        && lhs.new_version == rhs.new_version
        && lhs.release_reason == rhs.release_reason;
}

bool expiredEventEquals(const RestrictionExpiredEvent& lhs, const RestrictionExpiredEvent& rhs)
{
    return lhs.restriction_id == rhs.restriction_id
        && lhs.restriction_type == rhs.restriction_type
        && lhs.previous_status == rhs.previous_status
        && lhs.new_status == rhs.new_status
        && lhs.previous_version == rhs.previous_version
        && lhs.new_version == rhs.new_version
        && lhs.expires_at == rhs.expires_at;
}

bool executionAuthorizationIntentEventEquals(const ExecutionAuthorizationIntentEvent& lhs, const ExecutionAuthorizationIntentEvent& rhs)
{
    return lhs.operation_id == rhs.operation_id && lhs.attempt_id == rhs.attempt_id && lhs.attempt_number == rhs.attempt_number;
}

bool lateResolutionWarningEventEquals(const LateResolutionWarningEvent& lhs, const LateResolutionWarningEvent& rhs)
{
    return lhs.operation_id == rhs.operation_id
        && lhs.attempt_id == rhs.attempt_id
        && lhs.attempt_number == rhs.attempt_number
        && lhs.execution_outcome == rhs.execution_outcome
        && lhs.verification_outcome == rhs.verification_outcome
        && lhs.resulting_lifecycle_state == rhs.resulting_lifecycle_state;
}

bool operationAttemptDispositionEventEquals(const OperationAttemptDispositionEvent& lhs,  const OperationAttemptDispositionEvent& rhs)
{
    return lhs.operation_id == rhs.operation_id
        && lhs.attempt_id == rhs.attempt_id
        && lhs.attempt_number == rhs.attempt_number
        && lhs.execution_status == rhs.execution_status
        && lhs.verification_outcome == rhs.verification_outcome
        && lhs.resulting_lifecycle_state == rhs.resulting_lifecycle_state;
}

} // namespace

bool eventDataEquals(const EventData& lhs, const EventData& rhs)
{
    if (lhs.domain != rhs.domain || lhs.source != rhs.source || lhs.payload.index() != rhs.payload.index())
    {
        return false;
    }

    if (const auto* left = std::get_if<RestrictionRegisteredEvent>(&lhs.payload))
    {
        const auto* right = std::get_if<RestrictionRegisteredEvent>(&rhs.payload);

        return right != nullptr && registeredEventEquals(*left, *right);
    }

    if (const auto* left = std::get_if<RestrictionReleasedEvent>(&lhs.payload))
    {
        const auto* right = std::get_if<RestrictionReleasedEvent>(&rhs.payload);

        return right != nullptr && releasedEventEquals(*left, *right);
    }

    if (const auto* left = std::get_if<RestrictionExpiredEvent>(&lhs.payload))
    {
        const auto* right = std::get_if<RestrictionExpiredEvent>(&rhs.payload);

        return right != nullptr && expiredEventEquals(*left, *right);
    }

    if (const auto* left = std::get_if<ExecutionAuthorizationIntentEvent>(&lhs.payload))
    {
        const auto* right = std::get_if<ExecutionAuthorizationIntentEvent>(&rhs.payload);

        return right != nullptr && executionAuthorizationIntentEventEquals(*left, *right);
    }

    if (const auto* left = std::get_if<LateResolutionWarningEvent>(&lhs.payload))
    {
        const auto* right = std::get_if<LateResolutionWarningEvent>(&rhs.payload);

        return right != nullptr && lateResolutionWarningEventEquals(*left, *right);
    }

    if (const auto* left = std::get_if<OperationAttemptDispositionEvent>(&lhs.payload))
    {
        const auto* right = std::get_if<OperationAttemptDispositionEvent>(&rhs.payload);

        return right != nullptr && operationAttemptDispositionEventEquals(*left, *right);
    }

    return false;
}

bool pendingEventContentEquals(const PendingEvent& lhs, const PendingEvent& rhs)
{
    return lhs.getEventId() == rhs.getEventId() && lhs.getTimestamp() == rhs.getTimestamp() && eventDataEquals(lhs.getData(), rhs.getData());
}

} // namespace runtime
