#ifndef RUNTIME_ADMISSION_CONTROLLER_INITIALIZATION_RESULT_HPP
#define RUNTIME_ADMISSION_CONTROLLER_INITIALIZATION_RESULT_HPP

#include <string>

#include "runtime/admission_control/admission_controller_initialization_status.hpp"
#include "runtime/admission_control/policy_configuration_validation_result.hpp"

namespace runtime
{

struct AdmissionControllerInitializationResult
{
    AdmissionControllerInitializationStatus status{AdmissionControllerInitializationStatus::POLICY_INSTANTIATION_ERROR};

    PolicyConfigurationValidationResult configuration_validation_result{};

    std::string failed_policy_id{};

    std::string factory_error_code{};
};

} // namespace runtime

#endif // RUNTIME_ADMISSION_CONTROLLER_INITIALIZATION_RESULT_HPP

