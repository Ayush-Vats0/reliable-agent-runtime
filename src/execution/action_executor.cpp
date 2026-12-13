#include "runtime/execution/action_executor.hpp"
#include "runtime/environment/environment_integration_configuration_error.hpp"
#include "runtime/execution/execution_request.hpp"

namespace runtime::execution
{

ExecutionResult ActionExecutor::execute(const ExecutionRequest& request, runtime::ExecutionAuthorization& authorization)
{
    // Authorization must be bound to this exact operation,
    // attempt, attempt number, and validated action.
    if (authorization.getOperationId() != request.operationId() || authorization.getAttemptId() != request.attemptId() ||
    authorization.getAttemptNumber() != request.attemptNumber() || authorization.getValidatedAction() != request.validatedAction())
    {
        return ExecutionResult(request.operationId(), request.attemptId(), ExecutionOutcome::UNKNOWN
    );}

    // Consume before crossing the environment boundary.
    // A consumed token can never authorize another invocation.
    if (!authorization.tryConsume())
    {
        return ExecutionResult(request.operationId(), request.attemptId(), ExecutionOutcome::UNKNOWN);
    }

    try
    {
        ExecutionResult result = execution_port_.execute(request);

        // Defend against a port returning a result for another attempt.
        if (result.operationId() != request.operationId() || result.attemptId() != request.attemptId())
        {
            return ExecutionResult(request.operationId(), request.attemptId(), ExecutionOutcome::UNKNOWN);
        }

        return result;
    }
    catch (const runtime::environment::EnvironmentIntegrationConfigurationError&)
    {
    // This is a configuration defect, not an execution outcome.
    // Preserve its classification for the Runtime boundary.
    throw;
    }
    catch (...)
    {
    // The environment may have acted before throwing.
    // Never retry here; the outcome is unresolved.
    return ExecutionResult(request.operationId(), request.attemptId(), ExecutionOutcome::UNKNOWN);
    }
}

std::optional<ExecutionResult> ActionExecutor::queryResult(const runtime::OperationId& operation_id, const runtime::AttemptId& attempt_id) const
{
    return execution_port_.queryResult(operation_id, attempt_id);
}

ExecutorHealthStatus ActionExecutor::queryExecutorHealthStatus() const noexcept
{
    return execution_port_.queryExecutorHealthStatus();
}

} // namespace runtime::execution
