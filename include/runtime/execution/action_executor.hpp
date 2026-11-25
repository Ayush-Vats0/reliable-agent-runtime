#pragma once

#include "runtime/execution/environment_execution_port.hpp"
#include "runtime/execution/execution_result.hpp"
#include "runtime/execution/execution_authorization.hpp"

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

private:
    EnvironmentExecutionPort& execution_port_;
};

} // namespace runtime::execution

