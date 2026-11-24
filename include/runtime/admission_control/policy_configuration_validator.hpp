#ifndef RUNTIME_ADMISSION_CONTROL_POLICY_CONFIGURATION_VALIDATOR_HPP
#define RUNTIME_ADMISSION_CONTROL_POLICY_CONFIGURATION_VALIDATOR_HPP

#include "runtime/admission_control/policy_configuration.hpp"
#include "runtime/admission_control/policy_configuration_structural_validator.hpp"
#include "runtime/admission_control/policy_configuration_validation_result.hpp"

namespace runtime
{

class PolicyConfigurationValidator final
{
public:
    [[nodiscard]]
    PolicyConfigurationValidationResult validate(const PolicyConfiguration& configuration) const;

private:
    PolicyConfigurationStructuralValidator structural_validator_;
};

} // namespace runtime

#endif // RUNTIME_ADMISSION_CONTROL_POLICY_CONFIGURATION_VALIDATOR_HPP

