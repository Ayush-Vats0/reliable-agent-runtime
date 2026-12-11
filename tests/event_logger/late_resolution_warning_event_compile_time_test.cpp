#include "runtime/event_logger/late_resolution_warning_event.hpp"
#include "runtime/event_logger/event_payload.hpp"

#include <cstdint>
#include <type_traits>
#include <variant>

namespace runtime
{

using WarningEvent = LateResolutionWarningEvent;

// The event must remain a simple aggregate data structure.
static_assert(std::is_aggregate_v<WarningEvent>, "LateResolutionWarningEvent must remain an aggregate");

// Verify the exact field types.
static_assert(std::is_same_v<decltype(WarningEvent::operation_id), OperationId>, "operation_id must use OperationId");

static_assert(std::is_same_v<decltype(WarningEvent::attempt_id), AttemptId>, "attempt_id must use AttemptId");

static_assert(std::is_same_v<decltype(WarningEvent::attempt_number), std::uint32_t>, "attempt_number must use std::uint32_t");

static_assert(std::is_same_v<decltype(WarningEvent::execution_outcome), execution::ExecutionOutcome>, "execution_outcome must use execution::ExecutionOutcome");

static_assert(std::is_same_v<decltype(WarningEvent::verification_outcome), verification::VerificationOutcome>,
    "verification_outcome must use verification::VerificationOutcome");

static_assert(std::is_same_v<decltype(WarningEvent::resulting_lifecycle_state), LifecycleState>, "resulting_lifecycle_state must use LifecycleState");

// Verify the EventPayload contract.
static_assert(std::variant_size_v<EventPayload> == 5, "EventPayload must contain five alternatives");

static_assert(std::is_same_v<std::variant_alternative_t<4, EventPayload>, LateResolutionWarningEvent>, "LateResolutionWarningEvent must be the fifth alternative");

static_assert(std::is_constructible_v<EventPayload, LateResolutionWarningEvent>, "EventPayload must be constructible from LateResolutionWarningEvent");

} // namespace runtime
