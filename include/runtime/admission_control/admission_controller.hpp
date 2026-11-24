#ifndef RUNTIME_ADMISSION_CONTROLLER_HPP
#define RUNTIME_ADMISSION_CONTROLLER_HPP

#include <memory>
#include <string>
#include <vector>

#include "runtime/admission_control/admission_controller_initialization_result.hpp"
#include "runtime/admission_control/admission_policy.hpp"
#include "runtime/admission_control/aggregate_admission_result.hpp"
#include "runtime/admission_control/policy_configuration.hpp"
#include "runtime/admission_control/policy_configuration_validator.hpp"
#include "runtime/admission_control/policy_factory.hpp"
#include "runtime/common/action_intent.hpp"
#include "runtime/common/policy_context.hpp"

namespace runtime
{

class AdmissionController final
{
public:
    [[nodiscard]]
    AdmissionControllerInitializationResult initialize(const PolicyConfiguration& configuration);

    [[nodiscard]]
    AggregateAdmissionResult evaluate(const ActionIntent& action_intent, const common::PolicyContext& policy_context) const;

    [[nodiscard]]
    bool isInitialized() const noexcept;

private:
    struct ConfiguredPolicy final
    {
        std::string policy_id;
        std::unique_ptr<AdmissionPolicy> policy;
    };

    PolicyConfigurationValidator configuration_validator_{};
    PolicyFactory policy_factory_{};

    std::vector<ConfiguredPolicy> policies_{};

    bool initialized_{false};
};

} // namespace runtime

#endif // RUNTIME_ADMISSION_CONTROLLER_HPP
