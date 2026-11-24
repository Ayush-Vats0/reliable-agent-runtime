#include "runtime/admission_control/action_type_allowlist_policy.hpp"

#include "runtime/common/action_type_id.hpp"

namespace runtime
{

PolicyResult ActionTypeAllowlistPolicy::evaluate(const ActionIntent& action_intent, const common::PolicyContext& policy_context) const
{
    // This policy evaluates the stable action type ID supplied
    // through PolicyContext. The ActionIntent is not needed by
    // this particular policy.
    static_cast<void>(action_intent);

    PolicyResult result;
    result.policy_id = policy_id_;

    if (policy_id_.empty())
    {
        result.outcome = PolicyOutcome::ERROR;
        result.reason_codes.push_back("POLICY_ID_INVALID");
        result.error_message = "The policy ID is empty.";

        return result;
    }

    if (allowed_action_types_.empty())
    {
        result.outcome = PolicyOutcome::ERROR;
        result.reason_codes.push_back("ALLOWLIST_CONFIGURATION_EMPTY");
        result.error_message = "The action type allowlist is empty.";

        return result;
    }

    const common::ActionTypeId& action_type_id = policy_context.actionTypeId();

    if (!action_type_id.isValid())
    {
        result.outcome = PolicyOutcome::ERROR;
        result.reason_codes.push_back("ACTION_TYPE_ID_INVALID");
        result.error_message = "The policy context contains an invalid action type ID.";

        return result;
    }

    const std::string& action_type = action_type_id.value();

    if (allowed_action_types_.find(action_type) != allowed_action_types_.end())
    {
        result.outcome = PolicyOutcome::PASS;
        result.reason_codes.push_back("ACTION_TYPE_ALLOWLIST_MATCH");

        return result;
    }

    result.outcome = PolicyOutcome::REJECT;
    result.reason_codes.push_back("ACTION_TYPE_NOT_ALLOWLISTED");

    return result;
}

} // namespace runtime
