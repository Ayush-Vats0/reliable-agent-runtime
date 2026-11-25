#include "runtime/execution/action_executor.hpp"

namespace runtime::execution
{

ExecutionResult ActionExecutor::execute(const ExecutionRequest& request, runtime::ExecutionAuthorization& authorization)
{
    // Authorization must be correlated with this request.
    if (authorization.getOperationId() != request.operationId() || authorization.getAttemptId() != request.attemptId())
    {
        return ExecutionResult(request.operationId(), request.attemptId(), ExecutionOutcome::UNKNOWN);
    }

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
    catch (...)
    {
        // The environment may have acted before throwing.
        // Never retry here; the outcome is unresolved.
        return ExecutionResult(request.operationId(), request.attemptId(), ExecutionOutcome::UNKNOWN);
    }
}

} // namespace runtime::execution

