
#ifndef ADVANCE_PENDING_OPERATIONS_RESULT_HPP
#define ADVANCE_PENDING_OPERATIONS_RESULT_HPP

#include "runtime/operation/operation_id.hpp"
#include "runtime/runtime_controller/pre_execution_barrier_state.hpp"
#include "runtime/event_logger/event_results.hpp"

#include <optional>
#include <vector>

namespace runtime
{

struct PreExecutionEventSubmissionResult final
{
    OperationId operation_id;
    EventSubmissionResult submission_result;
};

struct PreExecutionBarrierSnapshot final
{
    OperationId operation_id;
    PreExecutionBarrierState state;
};

struct AdvancePendingOperationsResult final
{
    std::vector<PreExecutionEventSubmissionResult> submission_results{};

    std::optional<EventReconciliationResult> reconciliation_result{};

    std::optional<EventAppendAttemptResult> append_attempt_result{};

    std::vector<PreExecutionBarrierSnapshot> barriers{};
};

} // namespace runtime

#endif // ADVANCE_PENDING_OPERATIONS_RESULT_HPP
