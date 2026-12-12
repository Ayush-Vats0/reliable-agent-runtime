
#include "runtime/execution/execution_result.hpp"

#include <type_traits>
#include <memory>

using runtime::execution::ExecutionResult;
using runtime::execution::ExecutionEffectDisposition;
using runtime::execution::ExecutionEvidence;

static_assert(std::is_copy_constructible_v<ExecutionResult>);
static_assert(std::is_move_constructible_v<ExecutionResult>);

static_assert(!std::is_copy_assignable_v<ExecutionResult>);
static_assert(!std::is_move_assignable_v<ExecutionResult>);

static_assert(std::is_constructible_v<
    ExecutionResult,
    const runtime::OperationId&,
    const runtime::AttemptId&,
    runtime::execution::ExecutionOutcome,
    std::shared_ptr<const ExecutionEvidence>,
    ExecutionEffectDisposition
>);

static_assert(std::is_same_v<decltype(std::declval<const ExecutionResult&>().effectDisposition()), ExecutionEffectDisposition>);

