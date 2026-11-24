#ifndef RUNTIME_ADMISSION_POLICY_HPP
#define RUNTIME_ADMISSION_POLICY_HPP

#include "runtime/admission_control/policy_result.hpp"
#include "runtime/common/action_intent.hpp"
#include "runtime/common/policy_context.hpp"

namespace runtime
{

class AdmissionPolicy
{
public:
    virtual ~AdmissionPolicy() = default;

    [[nodiscard]]
    virtual PolicyResult evaluate(const ActionIntent& action_intent, const common::PolicyContext& policy_context) const = 0;
};

} // namespace runtime

#endif // RUNTIME_ADMISSION_POLICY_HPP

