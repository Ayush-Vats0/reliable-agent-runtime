#include <optional>
#include <string>
#include <type_traits>
#include <vector>

#include "runtime/runtime_controller/runtime_controller.hpp"
#include "runtime/operation/operation_snapshot.hpp"
#include "runtime/operation/operation_id.hpp"
#include "runtime/operation/lifecycle_state.hpp"
#include "runtime/operation/execution_attempt_snapshot.hpp"
#include "runtime/operation/operation_failure_kind.hpp"

namespace
{

using namespace runtime;

// RuntimeController must expose a public, const-qualified retrieval method
// with the exact agreed signature.
using GetOperationResultSignature = std::optional<OperationSnapshot> (RuntimeController::*)(const OperationId&) const;

static_assert(std::is_same_v<decltype(static_cast<GetOperationResultSignature>(&RuntimeController::getOperationResult)), GetOperationResultSignature>,
    "RuntimeController::getOperationResult must have the agreed public signature.");

// OperationSnapshot must retain its agreed data structure and field types.
static_assert(std::is_same_v<decltype(OperationSnapshot::operation_id), OperationId>, "OperationSnapshot::operation_id must be an OperationId.");

static_assert(std::is_same_v<decltype(OperationSnapshot::lifecycle_state), LifecycleState>, "OperationSnapshot::lifecycle_state must be a LifecycleState.");

static_assert(std::is_same_v<decltype(OperationSnapshot::attempts), std::vector<ExecutionAttemptSnapshot>>,
     "OperationSnapshot::attempts must be a vector of ExecutionAttemptSnapshot.");

static_assert(std::is_same_v<decltype(OperationSnapshot::failure_kind), std::optional<OperationFailureKind>>,
     "OperationSnapshot::failure_kind must be an optional OperationFailureKind.");

static_assert(std::is_same_v<decltype(OperationSnapshot::failure_detail), std::optional<std::string>>,
    "OperationSnapshot::failure_detail must be an optional string.");

}
