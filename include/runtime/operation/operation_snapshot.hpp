#ifndef OPERATION_SNAPSHOT_HPP
#define OPERATION_SNAPSHOT_HPP

#include <vector>
#include <optional>
#include <string>

#include "runtime/operation/operation_failure_kind.hpp"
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
    std::optional<OperationFailureKind> failure_kind;
    std::optional<std::string> failure_detail;
};

}

#endif

