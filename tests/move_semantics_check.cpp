#include <type_traits>

#include "runtime/attempt_id.hpp"
#include "runtime/operation_id.hpp"
#include "runtime/restriction_id.hpp"
#include "runtime/event_id.hpp"
#include "runtime/execution_attempt.hpp"

static_assert(std::is_nothrow_move_constructible_v<runtime::AttemptId>);
static_assert(std::is_nothrow_move_constructible_v<runtime::OperationId>);
static_assert(std::is_nothrow_move_constructible_v<runtime::RestrictionId>);
static_assert(std::is_nothrow_move_constructible_v<runtime::EventId>);
static_assert(std::is_nothrow_move_constructible_v<runtime::ExecutionAttempt>);

//to test the move semantics
