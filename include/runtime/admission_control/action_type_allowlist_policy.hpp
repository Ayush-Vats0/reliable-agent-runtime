#ifndef RUNTIME_ACTION_TYPE_ALLOWLIST_POLICY_HPP
#define RUNTIME_ACTION_TYPE_ALLOWLIST_POLICY_HPP

#include "runtime/admission_control/admission_policy.hpp"

#include <set>
#include <string>
#include <utility>

namespace runtime
{

class ActionTypeAllowlistPolicy final : public AdmissionPolicy
{
public:
    ActionTypeAllowlistPolicy(std::string policy_id, std::set<std::string> allowed_action_types)
        : policy_id_(std::move(policy_id)), allowed_action_types_(std::move(allowed_action_types))
    {
    }

    [[nodiscard]]
    PolicyResult evaluate(const ActionIntent& action_intent, const common::PolicyContext& policy_context) const override;

private:
    std::string policy_id_;
    std::set<std::string> allowed_action_types_;
};

} // namespace runtime

#endif // RUNTIME_ACTION_TYPE_ALLOWLIST_POLICY_HPP

