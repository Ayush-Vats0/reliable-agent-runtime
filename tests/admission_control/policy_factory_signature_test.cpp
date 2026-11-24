#include "runtime/admission_control/policy_factory.hpp"

#include <memory>
#include <type_traits>

namespace runtime
{
namespace admission_control
{
namespace compile_time_checks
{

using PolicyFactoryCreatePolicySignature = PolicyInstantiationResult (PolicyFactory::*)(const PolicyConfigurationEntry&) const;

static_assert(std::is_same<decltype(&PolicyFactory::createPolicy), PolicyFactoryCreatePolicySignature>::value,
             "PolicyFactory::createPolicy must have the expected signature");

static_assert(std::is_same<decltype(PolicyInstantiationResult{}.policy), std::unique_ptr<AdmissionPolicy>>::value, "PolicyInstantiationResult must own the policy");

} // namespace compile_time_checks
} // namespace admission_control
} // namespace runtime

