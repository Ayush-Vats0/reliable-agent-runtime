#include <type_traits>

#include "runtime/operation/attempt_id.hpp"
#include "runtime/operation/operation_id.hpp"
#include "runtime/restriction_registry/restriction_id.hpp"
#include "runtime/common/event_id.hpp"
#include "runtime/operation/execution_attempt.hpp"

static_assert(std::is_nothrow_move_constructible_v<runtime::AttemptId>);
static_assert(std::is_nothrow_move_constructible_v<runtime::OperationId>);
static_assert(std::is_nothrow_move_constructible_v<runtime::RestrictionId>);
static_assert(std::is_nothrow_move_constructible_v<runtime::EventId>);
static_assert(std::is_nothrow_move_constructible_v<runtime::ExecutionAttempt>);

//to test the move semantics
