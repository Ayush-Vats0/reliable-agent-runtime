#ifndef LATE_RESOLUTION_WARNING_EVENT_HPP
#define LATE_RESOLUTION_WARNING_EVENT_HPP

#include "runtime/operation/operation_id.hpp"
#include "runtime/operation/attempt_id.hpp"
#include "runtime/operation/lifecycle_state.hpp"
#include "runtime/execution/execution_outcome.hpp"
#include "runtime/verification/verification_outcome.hpp"

#include <cstdint>

namespace runtime
{

struct LateResolutionWarningEvent
{
    OperationId operation_id;
    AttemptId attempt_id;
    std::uint32_t attempt_number;

    execution::ExecutionOutcome execution_outcome;
    verification::VerificationOutcome verification_outcome;

    LifecycleState resulting_lifecycle_state;
};

} // namespace runtime

#endif // LATE_RESOLUTION_WARNING_EVENT_HPP
