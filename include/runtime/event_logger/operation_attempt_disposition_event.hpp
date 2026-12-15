#ifndef OPERATION_ATTEMPT_DISPOSITION_EVENT_HPP
#define OPERATION_ATTEMPT_DISPOSITION_EVENT_HPP

#include "runtime/operation/operation_id.hpp"
#include "runtime/operation/attempt_id.hpp"
#include "runtime/operation/execution_status.hpp"
#include "runtime/operation/lifecycle_state.hpp"
#include "runtime/verification/verification_outcome.hpp"

#include <cstdint>
#include <optional>

namespace runtime
{

struct OperationAttemptDispositionEvent
{
    OperationId operation_id;
    AttemptId attempt_id;
    std::uint32_t attempt_number;

    ExecutionStatus execution_status;
    std::optional<verification::VerificationOutcome> verification_outcome;

    LifecycleState resulting_lifecycle_state;
};

} // namespace runtime

#endif // OPERATION_ATTEMPT_DISPOSITION_EVENT_HPP

