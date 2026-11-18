#include "runtime/operation/attempt_status_update_authorization.hpp"

namespace runtime
{

AttemptStatusUpdateAuthorization::AttemptStatusUpdateAuthorization(const OperationId& operation_id, const AttemptId& attempt_id, ExecutionStatus expected_status,
                                  ExecutionStatus requested_status)
                                 : operation_id(operation_id), attempt_id(attempt_id), expected_status(expected_status), requested_status(requested_status),
                                   consumed(false)
{
}

const OperationId& AttemptStatusUpdateAuthorization::getOperationId() const
{
    return operation_id;
}

const AttemptId& AttemptStatusUpdateAuthorization::getAttemptId() const
{
    return attempt_id;
}

ExecutionStatus AttemptStatusUpdateAuthorization::getExpectedStatus() const
{
    return expected_status;
}

ExecutionStatus AttemptStatusUpdateAuthorization::getRequestedStatus() const
{
    return requested_status;
}

bool AttemptStatusUpdateAuthorization::tryConsume()
{
    if (consumed)
    {
        return false;
    }

    consumed = true;
    return true;
}

}
