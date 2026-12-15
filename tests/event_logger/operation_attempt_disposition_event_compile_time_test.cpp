#include "runtime/event_logger/operation_attempt_disposition_event.hpp"
#include "runtime/event_logger/event_payload.hpp"
#include "runtime/event_logger/pending_event.hpp"
#include <cstdint>
#include <optional>
#include <type_traits>
#include <variant>

namespace runtime
{

using AttemptDispositionEvent = OperationAttemptDispositionEvent;

static_assert(std::is_aggregate_v<AttemptDispositionEvent>, "OperationAttemptDispositionEvent must remain an aggregate");

static_assert(std::is_same_v<decltype(AttemptDispositionEvent::operation_id), OperationId>, "operation_id must use OperationId");

static_assert(std::is_same_v<decltype(AttemptDispositionEvent::attempt_id), AttemptId>, "attempt_id must use AttemptId");

static_assert(std::is_same_v<decltype(AttemptDispositionEvent::attempt_number), std::uint32_t>, "attempt_number must use std::uint32_t");

static_assert(std::is_same_v<decltype(AttemptDispositionEvent::execution_status), ExecutionStatus>, "execution_status must use ExecutionStatus");

static_assert(
    std::is_same_v<
        decltype(AttemptDispositionEvent::verification_outcome), std::optional<verification::VerificationOutcome>>, "verification_outcome must remain optional");

static_assert(std::is_same_v<decltype(AttemptDispositionEvent::resulting_lifecycle_state), LifecycleState>, "resulting_lifecycle_state must use LifecycleState");

static_assert(std::variant_size_v<EventPayload> == 6, "EventPayload must contain six alternatives");

static_assert(
    std::is_same_v< std::variant_alternative_t<5, EventPayload>, OperationAttemptDispositionEvent>,"OperationAttemptDispositionEvent must be the sixth alternative");

static_assert(std::is_constructible_v<EventPayload, OperationAttemptDispositionEvent>,"EventPayload must be constructible from OperationAttemptDispositionEvent");

static_assert(!std::is_copy_assignable_v<PendingEvent>, "PendingEvent must not be copy-assignable");

static_assert(!std::is_move_assignable_v<PendingEvent>, "PendingEvent must not be move-assignable");

static_assert(std::is_same_v<decltype(std::declval<const PendingEvent&>().getData()), const EventData&>, "PendingEvent must expose stored EventData as const");

} // namespace runtime

