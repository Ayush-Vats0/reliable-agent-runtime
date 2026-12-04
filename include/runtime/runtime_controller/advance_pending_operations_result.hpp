#ifndef ADVANCE_PENDING_OPERATIONS_RESULT_HPP
#define ADVANCE_PENDING_OPERATIONS_RESULT_HPP
#include "runtime/verification/verification_result.hpp"
#include "runtime/operation/operation_id.hpp"
#include "runtime/runtime_controller/pre_execution_barrier_state.hpp"
#include "runtime/event_logger/event_results.hpp"
#include "runtime/execution/execution_result.hpp"
#include "runtime/restriction_registry/restriction_event_transaction_resolution_result.hpp"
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

    std::optional<RestrictionEventTransactionResolutionResult> restriction_resolution_result{};

    std::vector<PreExecutionBarrierSnapshot> barriers{};

    std::vector<execution::ExecutionResult> execution_results{};

    std::vector<verification::VerificationResult> verification_results{};
};

} // namespace runtime

#endif // ADVANCE_PENDING_OPERATIONS_RESULT_HPP
