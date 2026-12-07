#include <type_traits>

#include "runtime/recovery/recovery_failure_class.hpp"

namespace
{

using namespace runtime::recovery;

static_assert(std::is_enum_v<RecoveryFailureClass>, "RecoveryFailureClass must remain an enum.");

static_assert(static_cast<int>(RecoveryFailureClass::INVALID_ACTION) == 0, "INVALID_ACTION value must remain stable.");

static_assert(static_cast<int>(RecoveryFailureClass::CONFIRMED_EXECUTION_FAILURE) == 1, "CONFIRMED_EXECUTION_FAILURE value must remain stable.");

static_assert(static_cast<int>(RecoveryFailureClass::OUTCOME_MISMATCH) == 2, "OUTCOME_MISMATCH value must remain stable.");

static_assert(static_cast<int>(RecoveryFailureClass::UNRESOLVED_EXECUTION_OUTCOME) == 3, "UNRESOLVED_EXECUTION_OUTCOME value must remain stable.");

}
