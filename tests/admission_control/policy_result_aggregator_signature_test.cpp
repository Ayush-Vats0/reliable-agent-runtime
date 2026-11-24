#include <type_traits>
#include <vector>

#include "runtime/admission_control/policy_result_aggregator.hpp"

namespace runtime
{

using PolicyResultAggregatorSignature = AggregateAdmissionResult (*)( std::vector<PolicyResult>);

static_assert(std::is_same_v<decltype(&aggregatePolicyResults), PolicyResultAggregatorSignature>,"aggregatePolicyResults signature has changed");

} // namespace runtime

