#include "runtime/admission_control/policy_configuration_validator.hpp"

#include "runtime/admission_control/action_type_allowlist_parameters.hpp"
#include "runtime/admission_control/policy_type_catalogue.hpp"

#include <cctype>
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

void addIssue(PolicyConfigurationValidationResult& result, PolicyConfigurationErrorCode error_code, const std::string& policy_id, const std::string& message)
{
    result.issues.push_back({error_code, policy_id, message});
}

const char* getAllowlistParseIssueMessage(ActionTypeAllowlistParseStatus status)
{
    using ParseStatus = ActionTypeAllowlistParseStatus;

    switch (status)
    {
        case ParseStatus::EMPTY_PARAMETER:
            return "allowed_action_types must not be empty.";

        case ParseStatus::EMPTY_TOKEN:
            return "allowed_action_types contains an empty or whitespace-only identifier.";

        case ParseStatus::INVALID_IDENTIFIER:
            return "Action type identifiers must not contain whitespace.";

        case ParseStatus::DUPLICATE_IDENTIFIER:
            return "allowed_action_types contains a duplicate identifier.";

        case ParseStatus::VALID:
            return nullptr;
    }

    return "allowed_action_types contains an invalid parameter.";
}

void validateActionTypeAllowlistParameters(const PolicyConfigurationEntry& entry, PolicyConfigurationValidationResult& result)
{
    constexpr const char* required_parameter = "allowed_action_types";

    const auto parameter_iterator = entry.parameters.find(required_parameter);

    if (parameter_iterator == entry.parameters.end())
    {
        addIssue(result, PolicyConfigurationErrorCode::INVALID_POLICY_PARAMETERS, entry.policy_id,"ACTION_TYPE_ALLOWLIST requires the allowed_action_types parameter.");

        return;
    }

    if (entry.parameters.size() != 1)
    {
        addIssue(result, PolicyConfigurationErrorCode::INVALID_POLICY_PARAMETERS, entry.policy_id,
                 "ACTION_TYPE_ALLOWLIST accepts only the allowed_action_types parameter.");
    }

    const auto parse_result = ActionTypeAllowlistParameters::parse(parameter_iterator->second);

    for (const auto parse_issue : parse_result.issues)
    {
        const char* message = getAllowlistParseIssueMessage(parse_issue);

        if (message == nullptr)
        {
            continue;
        }

        addIssue(result, PolicyConfigurationErrorCode::INVALID_POLICY_PARAMETERS, entry.policy_id, message);
    }
}

} // namespace

PolicyConfigurationValidationResult PolicyConfigurationValidator::validate(const PolicyConfiguration& configuration) const
{
    PolicyConfigurationValidationResult result = structural_validator_.validate(configuration);

    for (const PolicyConfigurationEntry& entry : configuration.entries())
    {
        if (isBlank(entry.policy_type))
        {
            continue;
        }

        if (entry.policy_type == admission_control::policy_types::ACTION_TYPE_ALLOWLIST)
        {
            validateActionTypeAllowlistParameters(entry, result);
        }
        else
        {
            addIssue(result, PolicyConfigurationErrorCode::UNSUPPORTED_POLICY_TYPE, entry.policy_id,"The configured policy type is not supported.");
        }
    }

    result.status = result.issues.empty() ? PolicyConfigurationValidationStatus::VALID : PolicyConfigurationValidationStatus::INVALID;

    return result;
}

} // namespace runtime
