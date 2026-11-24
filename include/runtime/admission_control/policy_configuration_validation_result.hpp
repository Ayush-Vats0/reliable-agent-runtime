#ifndef RUNTIME_POLICY_CONFIGURATION_VALIDATION_RESULT_HPP
#define RUNTIME_POLICY_CONFIGURATION_VALIDATION_RESULT_HPP

#include <string>
#include <vector>

namespace runtime
{

enum class PolicyConfigurationErrorCode
{
    EMPTY_POLICY_SET,
    EMPTY_POLICY_ID,
    DUPLICATE_POLICY_ID,
    EMPTY_POLICY_TYPE,
    UNSUPPORTED_POLICY_TYPE,
    INVALID_POLICY_PARAMETERS
};

struct PolicyConfigurationIssue
{
    PolicyConfigurationErrorCode error_code;

    std::string policy_id;

    std::string message;
};

enum class PolicyConfigurationValidationStatus
{
    VALID,
    INVALID
};

struct PolicyConfigurationValidationResult
{
    PolicyConfigurationValidationStatus status{PolicyConfigurationValidationStatus::INVALID};

    std::vector<PolicyConfigurationIssue> issues;
};

} // namespace runtime

#endif // RUNTIME_POLICY_CONFIGURATION_VALIDATION_RESULT_HPP
