#ifndef RUNTIME_POLICY_CONFIGURATION_STRUCTURAL_VALIDATOR_HPP
#define RUNTIME_POLICY_CONFIGURATION_STRUCTURAL_VALIDATOR_HPP

#include "runtime/admission_control/policy_configuration.hpp"
#include "runtime/admission_control/policy_configuration_validation_result.hpp"

namespace runtime
{

class PolicyConfigurationStructuralValidator final
{
public:
    [[nodiscard]]
    PolicyConfigurationValidationResult validate(const PolicyConfiguration& configuration) const;
};

} // namespace runtime

#endif // RUNTIME_POLICY_CONFIGURATION_STRUCTURAL_VALIDATOR_HPP

