#ifndef RUNTIME_LATE_RESOLUTION_RESULT_HPP
#define RUNTIME_LATE_RESOLUTION_RESULT_HPP

#include <optional>

#include "runtime/runtime_controller/late_resolution_status.hpp"
#include "runtime/runtime_controller/late_resolution_reason.hpp"
#include "runtime/operation/operation_id.hpp"
#include "runtime/operation/attempt_id.hpp"
#include "runtime/operation/lifecycle_state.hpp"

namespace runtime
{

struct LateResolutionResult final
{
    LateResolutionStatus status;

    LateResolutionReason reason;

    OperationId operation_id;

    AttemptId attempt_id;

    // Empty when the resulting lifecycle state could not be
    // established reliably.
    std::optional<LifecycleState> resulting_lifecycle_state{};
};

} // namespace runtime

#endif // RUNTIME_LATE_RESOLUTION_RESULT_HPP
