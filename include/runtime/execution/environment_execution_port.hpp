#pragma once

#include <optional>

#include "runtime/execution/execution_request.hpp"
#include "runtime/execution/execution_result.hpp"

namespace runtime::execution
{

class EnvironmentExecutionPort
{
public:
    virtual ~EnvironmentExecutionPort() = default;

    // Execute the requested attempt, or return its existing receipt.
    // A repeated AttemptId must never cause duplicate execution.
    [[nodiscard]]
    virtual ExecutionResult execute(const ExecutionRequest& request) = 0;

    // Read the current recorded result, if one exists.
    // This operation must never execute or re-execute an action.
    [[nodiscard]]
    virtual std::optional<ExecutionResult> queryResult(const runtime::OperationId& operation_id, const runtime::AttemptId& attempt_id) const = 0;
};

} // namespace runtime::execution

