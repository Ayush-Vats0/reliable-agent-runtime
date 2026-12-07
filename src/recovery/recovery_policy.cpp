#include "runtime/recovery/recovery_policy.hpp"
#include <stdexcept>
#include "runtime/recovery/recovery_policy_configuration_validator.hpp"

namespace runtime::recovery
{

RecoveryPolicy::RecoveryPolicy(const RecoveryPolicyConfiguration& configuration) : configuration_(configuration)
{
    const RecoveryPolicyConfigurationValidationResult validation_result = RecoveryPolicyConfigurationValidator::validate(configuration_);

    if (validation_result.status != RecoveryPolicyConfigurationValidationStatus::VALID)
    {
        throw std::invalid_argument("Recovery Policy configuration is invalid.");
    }
}

RecoveryDecision RecoveryPolicy::evaluate(const RecoveryDecisionContext& context) const
{
    switch (context.failureClass())
    {
        case RecoveryFailureClass::INVALID_ACTION:
            return RecoveryDecision(RecoveryDecisionType::RETRY_REJECTED, RecoveryDecisionReason::INVALID_ACTION);

        case RecoveryFailureClass::UNRESOLVED_EXECUTION_OUTCOME:
            return RecoveryDecision(RecoveryDecisionType::RECONCILIATION_REQUIRED, RecoveryDecisionReason::UNRESOLVED_EXECUTION_OUTCOME);

        case RecoveryFailureClass::CONFIRMED_EXECUTION_FAILURE:
        case RecoveryFailureClass::OUTCOME_MISMATCH:
            break;

        default:
            return RecoveryDecision(RecoveryDecisionType::RETRY_REJECTED, RecoveryDecisionReason::INVALID_RECOVERY_CONTEXT);
    }

    if (context.attemptsUsed() == 0)
    {
        return RecoveryDecision(RecoveryDecisionType::RETRY_REJECTED, RecoveryDecisionReason::NO_PRIOR_ATTEMPT);
    }

    if (context.attemptsUsed() >= configuration_.maximumAttempts())
    {
        return RecoveryDecision(RecoveryDecisionType::RETRY_REJECTED, RecoveryDecisionReason::MAXIMUM_ATTEMPTS_REACHED);
    }

    switch (context.retrySafety())
    {
        case RetrySafety::SAFE:
            return RecoveryDecision(RecoveryDecisionType::RETRY_APPROVED, RecoveryDecisionReason::RETRY_ELIGIBLE);

        case RetrySafety::UNSAFE:
            return RecoveryDecision(RecoveryDecisionType::RETRY_REJECTED, RecoveryDecisionReason::RETRY_UNSAFE);

        case RetrySafety::NOT_ESTABLISHED:
            return RecoveryDecision(RecoveryDecisionType::RETRY_REJECTED, RecoveryDecisionReason::RETRY_SAFETY_NOT_ESTABLISHED);

        default:
            return RecoveryDecision(RecoveryDecisionType::RETRY_REJECTED, RecoveryDecisionReason::INVALID_RECOVERY_CONTEXT);
    }
}

}
