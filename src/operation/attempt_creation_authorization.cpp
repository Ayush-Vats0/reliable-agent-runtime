#include "runtime/operation/attempt_creation_authorization.hpp"

namespace runtime
{

AttemptCreationAuthorization::AttemptCreationAuthorization(const OperationId& operation_id, const AttemptId& attempt_id, LifecycleState expected_state, 
                              std::size_t expected_attempt_count)
                             : operation_id(operation_id), attempt_id(attempt_id), expected_state(expected_state), expected_attempt_count(expected_attempt_count),
                               consumed(false)
{
}

const OperationId& AttemptCreationAuthorization::getOperationId() const
{
    return operation_id;
}

const AttemptId& AttemptCreationAuthorization::getAttemptId() const
{
    return attempt_id;
}

LifecycleState AttemptCreationAuthorization::getExpectedState() const
{
    return expected_state;
}

std::size_t AttemptCreationAuthorization::getExpectedAttemptCount() const
{
    return expected_attempt_count;
}

bool AttemptCreationAuthorization::tryConsume()
{
    if (consumed)
    {
        return false;
    }

    consumed = true;
    return true;
}

}
