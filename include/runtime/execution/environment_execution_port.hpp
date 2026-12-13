#pragma once

#include <optional>
#include <utility>

#include "runtime/execution/execution_request.hpp"
#include "runtime/execution/execution_result.hpp"
#include "runtime/execution/authoritative_execution_update.hpp"
#include "runtime/execution/executor_health_status.hpp"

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
    virtual std::optional<ExecutionResult> queryResult(
        const runtime::OperationId& operation_id,
        const runtime::AttemptId& attempt_id) const = 0;

   // Read the current executor-health status.
   // This operation must never execute or re-execute an action.
   [[nodiscard]]
   virtual ExecutorHealthStatus queryExecutorHealthStatus() const noexcept = 0;

protected:
    // Trusted adapter boundary.
    //
    // A concrete EnvironmentExecutionPort implementation may create
    // an authoritative update only after its upstream authority and
    // authenticity checks have succeeded.
    //
    // This factory does not perform those checks itself.
    [[nodiscard]]
    static AuthoritativeExecutionUpdate createAuthoritativeUpdate(ExecutionResult result)
    {
        return AuthoritativeExecutionUpdate(std::move(result));
    }
};

} // namespace runtime::execution
