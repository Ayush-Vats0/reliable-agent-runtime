#include "runtime/execution/execution_result.hpp"

#include <type_traits>

using runtime::execution::ExecutionResult;

static_assert(std::is_copy_constructible_v<ExecutionResult>);
static_assert(std::is_move_constructible_v<ExecutionResult>);

static_assert(!std::is_copy_assignable_v<ExecutionResult>);
static_assert(!std::is_move_assignable_v<ExecutionResult>);
