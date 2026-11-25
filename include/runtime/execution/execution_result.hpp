#pragma once

#include "runtime/operation/operation_id.hpp"
#include "runtime/operation/attempt_id.hpp"
#include "runtime/execution/execution_outcome.hpp"

namespace runtime::execution
{

class ExecutionResult final
{
public:
    ExecutionResult(const runtime::OperationId& operation_id, const runtime::AttemptId& attempt_id, ExecutionOutcome outcome)
        : operation_id_(operation_id), attempt_id_(attempt_id), outcome_(outcome)
    {
    }

    ExecutionResult(const ExecutionResult&) = default;
    ExecutionResult(ExecutionResult&&) noexcept = default;

    ExecutionResult& operator=(const ExecutionResult&) = delete;
    ExecutionResult& operator=(ExecutionResult&&) = delete;

    [[nodiscard]]
    const runtime::OperationId& operationId() const noexcept
    {
        return operation_id_;
    }

    [[nodiscard]]
    const runtime::AttemptId& attemptId() const noexcept
    {
        return attempt_id_;
    }

    [[nodiscard]]
    ExecutionOutcome outcome() const noexcept
    {
        return outcome_;
    }

private:
    const runtime::OperationId operation_id_;
    const runtime::AttemptId attempt_id_;
    const ExecutionOutcome outcome_;
};

} // namespace runtime::execution
