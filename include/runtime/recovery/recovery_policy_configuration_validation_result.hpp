#ifndef RUNTIME_RECOVERY_POLICY_CONFIGURATION_VALIDATION_RESULT_HPP
#define RUNTIME_RECOVERY_POLICY_CONFIGURATION_VALIDATION_RESULT_HPP

#include <string>
#include <vector>

namespace runtime::recovery
{

enum class RecoveryPolicyConfigurationValidationStatus
{
    VALID,
    INVALID
};

enum class RecoveryPolicyConfigurationErrorCode
{
    MAXIMUM_ATTEMPTS_MUST_BE_POSITIVE
};

struct RecoveryPolicyConfigurationIssue
{
    RecoveryPolicyConfigurationErrorCode error_code;

    std::string message;
};

struct RecoveryPolicyConfigurationValidationResult
{
    RecoveryPolicyConfigurationValidationStatus status{RecoveryPolicyConfigurationValidationStatus::INVALID};

    std::vector<RecoveryPolicyConfigurationIssue> issues{};
};

}

#endif
