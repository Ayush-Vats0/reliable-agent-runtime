#ifndef RECOVERY_FAILURE_CLASS_HPP
#define RECOVERY_FAILURE_CLASS_HPP

namespace runtime::recovery
{

enum class RecoveryFailureClass
{
    INVALID_ACTION,
    CONFIRMED_EXECUTION_FAILURE,
    OUTCOME_MISMATCH,
    UNRESOLVED_EXECUTION_OUTCOME
};

}

#endif
