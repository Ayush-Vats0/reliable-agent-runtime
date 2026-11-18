#include "runtime/operation/lifecycle_authorization.hpp"

namespace runtime
{

LifecycleAuthorization::LifecycleAuthorization(const OperationId& operation_id, LifecycleState expected_state, LifecycleState requested_state)
    : operation_id(operation_id), expected_state(expected_state), requested_state(requested_state), consumed(false)
{
}

const OperationId& LifecycleAuthorization::getOperationId() const
{
    return operation_id;
}

LifecycleState LifecycleAuthorization::getExpectedState() const
{
    return expected_state;
}

LifecycleState LifecycleAuthorization::getRequestedState() const
{
    return requested_state;
}

bool LifecycleAuthorization::tryConsume()
{
    if (consumed)
    {
        return false;
    }

    consumed = true;
    return true;
}

}
