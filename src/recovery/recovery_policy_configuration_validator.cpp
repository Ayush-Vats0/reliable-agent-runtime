#include "runtime/recovery/recovery_policy_configuration_validator.hpp"

namespace runtime::recovery
{

RecoveryPolicyConfigurationValidationResult RecoveryPolicyConfigurationValidator::validate(const RecoveryPolicyConfiguration& configuration)
{
    RecoveryPolicyConfigurationValidationResult result;

    if (configuration.maximumAttempts() == 0)
    {
        result.issues.push_back({RecoveryPolicyConfigurationErrorCode::MAXIMUM_ATTEMPTS_MUST_BE_POSITIVE, "Maximum attempts must be greater than zero."});
    }

    result.status = result.issues.empty() ? RecoveryPolicyConfigurationValidationStatus::VALID : RecoveryPolicyConfigurationValidationStatus::INVALID;

    return result;
}

}
