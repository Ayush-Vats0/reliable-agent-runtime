#include "runtime/event_logger/execution_authorization_intent_event.hpp"
#include "runtime/event_logger/event_payload.hpp"

#include <cstdint>
#include <type_traits>
#include <variant>

namespace runtime
{

using AuthorizationIntentEvent = ExecutionAuthorizationIntentEvent;

// The event remains a simple aggregate data structure.
static_assert(std::is_aggregate_v<AuthorizationIntentEvent>, "ExecutionAuthorizationIntentEvent must remain an aggregate");

// Verify the exact field types.
static_assert(std::is_same_v<decltype(AuthorizationIntentEvent::operation_id), OperationId>, "operation_id must use OperationId");

static_assert(std::is_same_v<decltype(AuthorizationIntentEvent::attempt_id), AttemptId>, "attempt_id must use AttemptId");

static_assert(std::is_same_v<decltype(AuthorizationIntentEvent::attempt_number), std::uint32_t>, "attempt_number must use std::uint32_t");

// Verify EventPayload contains exactly four alternatives.
static_assert(std::variant_size_v<EventPayload> == 5, "EventPayload must contain five alternatives");

// Verify the new event is included as the fourth alternative.
static_assert(std::is_same_v<std::variant_alternative_t<3, EventPayload>, ExecutionAuthorizationIntentEvent>,
     "EventPayload must include ExecutionAuthorizationIntentEvent");

static_assert(std::is_constructible_v<EventPayload, ExecutionAuthorizationIntentEvent>, "EventPayload must be constructible from ExecutionAuthorizationIntentEvent");

} // namespace runtime
