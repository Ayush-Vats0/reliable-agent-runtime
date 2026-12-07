#ifndef RUNTIME_RECOVERY_POLICY_CONFIGURATION_VALIDATOR_HPP
#define RUNTIME_RECOVERY_POLICY_CONFIGURATION_VALIDATOR_HPP

#include "runtime/recovery/recovery_policy_configuration.hpp"
#include "runtime/recovery/recovery_policy_configuration_validation_result.hpp"

namespace runtime::recovery
{

class RecoveryPolicyConfigurationValidator final
{
public:

    [[nodiscard]]
    static RecoveryPolicyConfigurationValidationResult validate(const RecoveryPolicyConfiguration& configuration);
};

}

#endif
