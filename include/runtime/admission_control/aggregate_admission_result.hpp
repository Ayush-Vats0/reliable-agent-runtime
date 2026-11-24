#ifndef RUNTIME_AGGREGATE_ADMISSION_RESULT_HPP
#define RUNTIME_AGGREGATE_ADMISSION_RESULT_HPP

#include <optional>
#include <string>
#include <vector>

#include "runtime/admission_control/admission_decision.hpp"
#include "runtime/admission_control/admission_evaluation_status.hpp"
#include "runtime/admission_control/policy_result.hpp"

namespace runtime
{

struct AggregateAdmissionResult
{
    std::vector<PolicyResult> policy_results;

    std::optional<AdmissionDecision> decision;

    std::vector<std::string> reason_codes;

    AdmissionEvaluationStatus evaluation_status{AdmissionEvaluationStatus::ERROR};
};

} // namespace runtime

#endif // RUNTIME_AGGREGATE_ADMISSION_RESULT_HPP
