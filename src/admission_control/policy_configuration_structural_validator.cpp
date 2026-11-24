#include "runtime/admission_control/policy_configuration_structural_validator.hpp"

#include <cctype>
#include <set>
#include <string>

namespace runtime
{
namespace
{

bool isBlank(const std::string& value)
{
    for (const unsigned char character : value)
    {
        if (std::isspace(character) == 0)
        {
            return false;
        }
    }

    return true;
}

} // namespace

PolicyConfigurationValidationResult PolicyConfigurationStructuralValidator::validate(const PolicyConfiguration& configuration) const
{
    PolicyConfigurationValidationResult result;

    if (configuration.entries().empty())
    {
        result.issues.push_back({PolicyConfigurationErrorCode::EMPTY_POLICY_SET, {}, "Policy configuration must contain at least one policy."});
    }

    std::set<std::string> observed_policy_ids;

    for (const PolicyConfigurationEntry& entry : configuration.entries())
    {
        if (isBlank(entry.policy_id))
        {
            result.issues.push_back({PolicyConfigurationErrorCode::EMPTY_POLICY_ID, entry.policy_id, "Policy ID must not be empty or whitespace-only."});
        }
        else
        {
            const bool inserted = observed_policy_ids.insert(entry.policy_id).second;

            if (!inserted)
            {
                result.issues.push_back({PolicyConfigurationErrorCode::DUPLICATE_POLICY_ID, entry.policy_id, "Policy ID must be unique."});
            }
        }

        if (isBlank(entry.policy_type))
        {
            result.issues.push_back({PolicyConfigurationErrorCode::EMPTY_POLICY_TYPE, entry.policy_id, "Policy type must not be empty or whitespace-only."});
        }
    }

    result.status = result.issues.empty() ? PolicyConfigurationValidationStatus::VALID : PolicyConfigurationValidationStatus::INVALID;

    return result;
}

} // namespace runtime
