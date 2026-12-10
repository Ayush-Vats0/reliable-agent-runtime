#ifndef ADVANCE_PENDING_OPERATIONS_RESULT_HPP
#define ADVANCE_PENDING_OPERATIONS_RESULT_HPP
#include "runtime/verification/verification_result.hpp"
#include "runtime/operation/operation_id.hpp"
#include "runtime/runtime_controller/pre_execution_barrier_state.hpp"
#include "runtime/event_logger/event_results.hpp"
#include "runtime/execution/execution_result.hpp"
#include "runtime/restriction_registry/restriction_event_transaction_resolution_result.hpp"
#include "runtime/operation/attempt_id.hpp"
#include "runtime/operation/lifecycle_state.hpp"
#include "runtime/operation/execution_status.hpp"
#include "runtime/recovery/reconciliation_result.hpp"
#include <utility>
#include <string>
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


enum class CoordinationFailureStage
{

    BARRIER_INVARIANT_VALIDATION,

    INITIAL_DISPATCH_ATTEMPT_STATUS_UPDATE,
    INITIAL_DISPATCH_LIFECYCLE_TRANSITION,
    INITIAL_DISPATCH_POSTCONDITION_VALIDATION,

    EXECUTION_HANDOFF_EXCEPTION,
    EXECUTION_RESULT_IDENTITY_VALIDATION,
    EXECUTION_RESULT_OUTCOME_VALIDATION,
    EXECUTION_HANDOFF_STATE_VALIDATION,

    EXECUTION_RESULT_ATTEMPT_STATUS_UPDATE,
    EXECUTION_RESULT_LIFECYCLE_TRANSITION,
    EXECUTION_RESULT_POSTCONDITION_VALIDATION,

    VERIFICATION_OUTCOME_UPDATE,
    VERIFICATION_PRECONDITION_VALIDATION,
    VERIFICATION_OUTCOME_POSTCONDITION_VALIDATION,
    VERIFICATION_RESULT_LIFECYCLE_TRANSITION,
    RECONCILIATION_CANDIDATE_VALIDATION,
    RECONCILIATION_QUERY_INVOCATION,
    RECONCILIATION_RESULT_RETENTION,
    RECONCILIATION_RESULT_VALIDATION,
    RECONCILIATION_DISPOSITION_HANDLING
};

struct CoordinationFailure final
{
    OperationId operation_id;
    std::optional<AttemptId> attempt_id;
    CoordinationFailureStage stage;
    LifecycleState expected_lifecycle_state;
    std::optional<ExecutionStatus> retained_execution_status;
    std::optional<verification::VerificationOutcome> retained_verification_outcome;
    std::string detail;
};

struct ReconciliationAttemptResult final
{
    OperationId operation_id;
    AttemptId attempt_id;
    recovery::ReconciliationResult reconciliation_result;

    ReconciliationAttemptResult(
        const OperationId& operation_id_value,
        const AttemptId& attempt_id_value,
        recovery::ReconciliationResult&& reconciliation_result_value
    )
        : operation_id(operation_id_value),
          attempt_id(attempt_id_value),
          reconciliation_result(std::move(reconciliation_result_value))
    {
    }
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

    std::vector<ReconciliationAttemptResult> reconciliation_results{};

    std::optional<CoordinationFailure> coordination_failure{};
};

} // namespace runtime

#endif // ADVANCE_PENDING_OPERATIONS_RESULT_HPP
