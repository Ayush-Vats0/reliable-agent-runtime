#include <type_traits>

#include "runtime/operation/operation_failure_kind.hpp"

namespace
{

using namespace runtime;

static_assert(std::is_enum_v<OperationFailureKind>, "OperationFailureKind must remain an enum.");

static_assert(static_cast<int>(OperationFailureKind::FINAL_CONSISTENCY_VALIDATION_FAILURE) == 0, "Existing failure-kind value must remain stable.");

static_assert(static_cast<int>(OperationFailureKind::PRE_EXECUTION_EVENT_APPEND_FAILURE) == 1, "Existing failure-kind value must remain stable.");

static_assert(static_cast<int>(OperationFailureKind::PRE_EXECUTION_COORDINATION_FAILURE) == 2, "New coordination failure kind must be appended.");

}
