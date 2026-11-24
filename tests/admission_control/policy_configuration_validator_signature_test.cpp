#include "runtime/admission_control/policy_configuration_validator.hpp"

#include <type_traits>

namespace runtime
{
namespace admission_control
{
namespace compile_time_checks
{

using PolicyConfigurationValidatorValidateSignature = PolicyConfigurationValidationResult (PolicyConfigurationValidator::*)(const PolicyConfiguration&) const;

static_assert(std::is_same<decltype(&PolicyConfigurationValidator::validate), PolicyConfigurationValidatorValidateSignature>::value,
    "PolicyConfigurationValidator::validate must have the expected signature");

} // namespace compile_time_checks
} // namespace admission_control
} // namespace runtime

