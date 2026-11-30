#include "runtime/admission_control/policy_result_aggregator.hpp"

#include <utility>

namespace runtime
{

AggregateAdmissionResult aggregatePolicyResults(std::vector<PolicyResult> policy_results)
{
    AggregateAdmissionResult result{};

    result.policy_results = std::move(policy_results);

    bool has_reject = false;
    bool has_hold = false;
    bool has_error = false;

    for (const PolicyResult& policy_result : result.policy_results)
    {
        switch (policy_result.outcome)
        {
            case PolicyOutcome::PASS:
                break;

            case PolicyOutcome::REJECT:
                has_reject = true;
                break;

            case PolicyOutcome::HOLD:
                has_hold = true;
                break;

            case PolicyOutcome::ERROR:
                has_error = true;
                break;

            default:has_error = true;
            break;
        }
    }

    if (has_error)
    {
        result.evaluation_status = AdmissionEvaluationStatus::ERROR;
        result.reason_codes.push_back("POLICY_EVALUATION_ERROR");
    }
    else
    {
        result.evaluation_status = AdmissionEvaluationStatus::COMPLETED;
    }

    if (has_error)
    {
        // A policy evaluation error prevents a reliable
        // aggregate admission decision.
        result.decision = std::nullopt;
        return result;
    }

    if (has_reject)
    {
        result.decision = AdmissionDecision::REJECT;
        result.reason_codes.push_back("POLICY_REJECTED");
        return result;
    }

    if (has_hold)
    {
        result.decision = AdmissionDecision::HOLD;
        result.reason_codes.push_back("POLICY_HOLD");
        return result;
    }

    if (result.policy_results.empty())
    {
        // An empty policy set must not implicitly permit admission.
        result.evaluation_status = AdmissionEvaluationStatus::ERROR;
        result.decision = std::nullopt;
        result.reason_codes.push_back("NO_POLICY_RESULTS");
        return result;
    }

    result.decision = AdmissionDecision::ACCEPT;
    result.reason_codes.push_back("ALL_POLICIES_PASSED");

    return result;
}

} // namespace runtime
