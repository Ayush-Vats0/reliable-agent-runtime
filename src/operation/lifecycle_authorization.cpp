#include "runtime/operation/lifecycle_authorization.hpp"

#include <utility>

namespace runtime
{

LifecycleAuthorization::LifecycleAuthorization(const OperationId& operation_id, LifecycleState expected_state, LifecycleState requested_state,
    std::optional<OperationFailureKind> failure_kind, std::optional<std::string> failure_detail
)
    : operation_id(operation_id), expected_state(expected_state), requested_state(requested_state),
      failure_kind(failure_kind), failure_detail(std::move(failure_detail)), consumed(false)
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
