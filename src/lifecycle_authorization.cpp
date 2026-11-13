#include "runtime/lifecycle_authorization.hpp"

namespace runtime
{

LifecycleAuthorization::LifecycleAuthorization(const OperationId& operation_id, LifecycleState expected_state, LifecycleState requested_state)
    : operation_id(operation_id), expected_state(expected_state), requested_state(requested_state), consumed(false)
{
}

}
