#include "runtime/execution/execution_authorization.hpp"

namespace runtime
{

ExecutionAuthorization::ExecutionAuthorization(const OperationId& operation_id, const AttemptId& attempt_id)
    : operation_id(operation_id), attempt_id(attempt_id), consumed(false)
{
}

const OperationId& ExecutionAuthorization::getOperationId() const
{
    return operation_id;
}

const AttemptId& ExecutionAuthorization::getAttemptId() const
{
    return attempt_id;
}

bool ExecutionAuthorization::tryConsume()
{
    if (consumed)
    {
        return false;
    }

    consumed = true;
    return true;
}

}
