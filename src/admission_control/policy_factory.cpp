#include "runtime/admission_control/policy_factory.hpp"

#include "runtime/admission_control/action_type_allowlist_parameters.hpp"
#include "runtime/admission_control/action_type_allowlist_policy.hpp"
#include "runtime/admission_control/policy_type_catalogue.hpp"

#include <cctype>
#include <memory>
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

PolicyInstantiationResult makeError(const std::string& error_code)
{
    PolicyInstantiationResult result{};

    result.status = PolicyInstantiationStatus::ERROR;
    result.error_code = error_code;

    return result;
}

} // namespace

PolicyInstantiationResult PolicyFactory::createPolicy(const PolicyConfigurationEntry& entry) const
{
    if (isBlank(entry.policy_id))
    {
        return makeError("INVALID_POLICY_ID");
    }

    if (entry.policy_type != admission_control::policy_types::ACTION_TYPE_ALLOWLIST)
    {
        return makeError("UNSUPPORTED_POLICY_TYPE");
    }

    const auto parameter_iterator = entry.parameters.find("allowed_action_types");

    if (parameter_iterator == entry.parameters.end())
    {
        return makeError("MISSING_REQUIRED_PARAMETER");
    }

    if (entry.parameters.size() != 1U)
    {
        return makeError("INVALID_POLICY_PARAMETERS");
    }

    const ActionTypeAllowlistParseResult parse_result = ActionTypeAllowlistParameters::parse(parameter_iterator->second);

    if (parse_result.status != ActionTypeAllowlistParseStatus::VALID)
    {
        switch (parse_result.status)
        {
            case ActionTypeAllowlistParseStatus::EMPTY_PARAMETER:
                return makeError("EMPTY_ALLOWLIST_PARAMETER");

            case ActionTypeAllowlistParseStatus::EMPTY_TOKEN:
                return makeError("EMPTY_ALLOWLIST_TOKEN");

            case ActionTypeAllowlistParseStatus::INVALID_IDENTIFIER:
                return makeError("INVALID_ALLOWLIST_IDENTIFIER");

            case ActionTypeAllowlistParseStatus::DUPLICATE_IDENTIFIER:
                return makeError("DUPLICATE_ALLOWLIST_IDENTIFIER");

            case ActionTypeAllowlistParseStatus::VALID:
                break;
        }

        return makeError("INVALID_POLICY_PARAMETERS");
    }

    if (parse_result.action_type_ids.empty())
    {
        return makeError("EMPTY_ALLOWLIST");
    }

    PolicyInstantiationResult result{};

    result.status = PolicyInstantiationStatus::SUCCESS;
    result.policy = std::make_unique<ActionTypeAllowlistPolicy>(entry.policy_id, parse_result.action_type_ids);

    return result;
}

} // namespace runtime
