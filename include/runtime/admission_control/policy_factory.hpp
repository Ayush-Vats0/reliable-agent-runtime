
#ifndef RUNTIME_POLICY_FACTORY_HPP
#define RUNTIME_POLICY_FACTORY_HPP
#include "runtime/admission_control/admission_policy.hpp"
#include "runtime/admission_control/policy_configuration.hpp"

#include <memory>
#include <string>

namespace runtime
{

enum class PolicyInstantiationStatus
{
    SUCCESS,
    ERROR
};

struct PolicyInstantiationResult final
{
    PolicyInstantiationStatus status{PolicyInstantiationStatus::ERROR};

    std::unique_ptr<AdmissionPolicy> policy{};

    std::string error_code{};
};

class PolicyFactory final
{
public:
    [[nodiscard]]
    PolicyInstantiationResult createPolicy(const PolicyConfigurationEntry& entry) const;
};

} // namespace runtime

#endif // RUNTIME_POLICY_FACTORY_HPP
