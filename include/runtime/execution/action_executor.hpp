#pragma once

#include "runtime/execution/environment_execution_port.hpp"
#include "runtime/execution/execution_result.hpp"
#include "runtime/execution/execution_authorization.hpp"
#include <optional>

namespace runtime::execution
{

class ActionExecutor final
{
public:
    explicit ActionExecutor(EnvironmentExecutionPort& execution_port) noexcept : execution_port_(execution_port)
    {
    }

    ActionExecutor(const ActionExecutor&) = delete;
    ActionExecutor& operator=(const ActionExecutor&) = delete;

    ActionExecutor(ActionExecutor&&) = delete;
    ActionExecutor& operator=(ActionExecutor&&) = delete;

    [[nodiscard]]
    ExecutionResult execute(const ExecutionRequest& request, runtime::ExecutionAuthorization& authorization);

    [[nodiscard]]
    std::optional<ExecutionResult> queryResult(const runtime::OperationId& operation_id, const runtime::AttemptId& attempt_id) const;

    [[nodiscard]]
    bool isBoundTo(const EnvironmentExecutionPort& execution_port) const noexcept
    {
        return &execution_port_ == &execution_port;
    }

    [[nodiscard]]
    ExecutorHealthStatus queryExecutorHealthStatus() const noexcept;

private:
    EnvironmentExecutionPort& execution_port_;
};

} // namespace runtime::execution

