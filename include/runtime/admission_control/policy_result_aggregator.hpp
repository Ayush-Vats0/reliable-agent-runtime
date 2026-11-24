#ifndef RUNTIME_POLICY_RESULT_AGGREGATOR_HPP
#define RUNTIME_POLICY_RESULT_AGGREGATOR_HPP

#include <vector>

#include "runtime/admission_control/aggregate_admission_result.hpp"
#include "runtime/admission_control/policy_result.hpp"

namespace runtime
{

AggregateAdmissionResult aggregatePolicyResults(std::vector<PolicyResult> policy_results);

} // namespace runtime

#endif // RUNTIME_POLICY_RESULT_AGGREGATOR_HPP

