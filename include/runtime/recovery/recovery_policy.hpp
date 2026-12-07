#ifndef RUNTIME_RECOVERY_POLICY_HPP
#define RUNTIME_RECOVERY_POLICY_HPP

#include "runtime/recovery/recovery_policy_configuration.hpp"
#include "runtime/recovery/recovery_decision_context.hpp"
#include "runtime/recovery/recovery_decision.hpp"

namespace runtime::recovery
{

class RecoveryPolicy final
{
public:

    explicit RecoveryPolicy(const RecoveryPolicyConfiguration& configuration);

    [[nodiscard]]
    RecoveryDecision evaluate(const RecoveryDecisionContext& context) const;

private:

    RecoveryPolicyConfiguration configuration_;
};

}

#endif
