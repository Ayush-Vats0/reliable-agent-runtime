#ifndef OPERATION_SNAPSHOT_HPP
#define OPERATION_SNAPSHOT_HPP

#include <vector>

#include "runtime/operation/operation_id.hpp"
#include "runtime/operation/lifecycle_state.hpp"
#include "runtime/operation/execution_attempt_snapshot.hpp"

namespace runtime
{

struct OperationSnapshot
{
    OperationId operation_id;
    LifecycleState lifecycle_state;
    std::vector<ExecutionAttemptSnapshot> attempts;
};

}

#endif

