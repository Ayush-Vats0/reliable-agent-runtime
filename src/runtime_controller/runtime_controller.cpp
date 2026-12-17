#include "runtime/event_logger/execution_authorization_intent_event.hpp"
#include "runtime/event_logger/event_data.hpp"
#include "runtime/event_logger/event_domain.hpp"
#include "runtime/event_logger/event_source.hpp"
#include "runtime/event_logger/execution_authorization_intent_event.hpp"
#include "runtime/event_logger/event_statuses.hpp"
#include "runtime/runtime_controller/runtime_controller.hpp"
#include "runtime/runtime_controller/action_processing_result.hpp"
#include "runtime/operation/operation_factory.hpp"
#include "runtime/operation_registry/operation_registration_result.hpp"
#include "runtime/operation/lifecycle_authorization.hpp"
#include "runtime/operation/lifecycle_state.hpp"
#include "runtime/operation/lifecycle_transition_result.hpp"
#include "runtime/operation/attempt_creation_authorization.hpp"
#include "runtime/operation/attempt_creation_result.hpp"
#include "runtime/operation/operation_failure_kind.hpp"
#include "runtime/environment/environment_integration_configuration_error.hpp"
#include "runtime/operation/attempt_status_update_authorization.hpp"
#include "runtime/operation/attempt_update_result.hpp"
#include "runtime/operation/execution_status.hpp"
#include "runtime/execution/execution_authorization.hpp"
#include "runtime/execution/execution_request.hpp"
#include "runtime/execution/execution_result.hpp"
#include "runtime/execution/execution_outcome.hpp"
#include "runtime/operation/verification_status_update_authorization.hpp"
#include "runtime/operation_registry/operation_registry.hpp"
#include "runtime/recovery/recovery_decision_context.hpp"
#include "runtime/recovery/recovery_failure_class.hpp"
#include "runtime/recovery/retry_safety.hpp"
#include "runtime/recovery/recovery_decision.hpp"
#include "runtime/event_logger/late_resolution_warning_event.hpp"
#include "runtime/event_logger/event_statuses.hpp"
#include "runtime/event_logger/operation_attempt_disposition_event.hpp"
#include <string>
#include <optional>
#include <utility>
#include <stdexcept>
#include <unordered_set>
#include <variant>
#include <algorithm>
#include <cstdint>
#include <type_traits>
#include <chrono>
#include <limits>
#include <iostream>

namespace runtime
{

namespace
{

[[nodiscard]]
bool isRecognizedExecutionEffectDisposition(execution::ExecutionEffectDisposition disposition) noexcept
{
    switch (disposition)
    {
        case execution::ExecutionEffectDisposition::NO_EFFECT_CONFIRMED:
        case execution::ExecutionEffectDisposition::EFFECT_CONFIRMED:
        case execution::ExecutionEffectDisposition::EFFECT_UNKNOWN:
            return true;

        default:
            return false;
    }
}

[[nodiscard]]
std::optional<recovery::RetrySafety> assessRetrySafety(const execution::ExecutionResult& execution_result, execution::ExecutionOutcome expected_outcome) noexcept
{
    // Retry assessment is permitted only for the exact
    // terminal execution outcome expected by the caller.
    if (execution_result.outcome() != expected_outcome)
    {
        return std::nullopt;
    }

    switch (expected_outcome)
    {
        case execution::ExecutionOutcome::CONFIRMED_SUCCESS:
        case execution::ExecutionOutcome::CONFIRMED_FAILURE:
            break;

        case execution::ExecutionOutcome::PENDING:
        case execution::ExecutionOutcome::UNKNOWN:
        default:
            return std::nullopt;
    }

    switch (execution_result.effectDisposition())
    {
        case execution::ExecutionEffectDisposition::NO_EFFECT_CONFIRMED:
            return recovery::RetrySafety::SAFE;

        case execution::ExecutionEffectDisposition::EFFECT_CONFIRMED:
            return recovery::RetrySafety::UNSAFE;

        case execution::ExecutionEffectDisposition::EFFECT_UNKNOWN:
            return recovery::RetrySafety::NOT_ESTABLISHED;

        default:
            return std::nullopt;
    }
}

} // namespace

RuntimeController::RuntimeController(
    std::shared_ptr<const environment::EnvironmentIntegration> environment_integration,
    IEventLoggerRuntimeService& event_logger_service,
    RestrictionRegistry& restriction_registry,
    AdmissionController& admission_controller,
    OperationRegistry& operation_registry,
    execution::ActionExecutor& action_executor,
    IClock& clock,
    IdentifierProvider& identifier_provider,
    const recovery::RecoveryPolicyConfiguration& recovery_configuration,
    const recovery::ReconciliationConfiguration& reconciliation_configuration,
    std::uint32_t executor_health_unhealthy_observation_threshold
    )
    : environment_integration_(std::move(environment_integration)),
      event_logger_service_(event_logger_service),
      restriction_registry_(restriction_registry),
      admission_controller_(admission_controller),
      operation_registry_(operation_registry),
      action_executor_(action_executor),
      clock_(clock),
      identifier_provider_(identifier_provider),
      recovery_policy_(recovery_configuration),
      reconciliation_coordinator_(reconciliation_configuration, action_executor_, clock_),
      executor_health_unhealthy_observation_threshold_(executor_health_unhealthy_observation_threshold)
{
    if (!environment_integration_)
    {
        throw environment::EnvironmentIntegrationConfigurationError("RuntimeController requires a configured EnvironmentIntegration.");
    }

    if (!action_executor_.isBoundTo(environment_integration_->executionPort()))
    {
        throw environment::EnvironmentIntegrationConfigurationError("ActionExecutor is not bound to the EnvironmentIntegration execution port.");
    }

    if (executor_health_unhealthy_observation_threshold_ == 0U)
    {
        throw std::invalid_argument("Executor-health unhealthy observation threshold must be greater than zero.");
    }
}

std::optional<OperationSnapshot> RuntimeController::getOperationResult(const OperationId& operation_id) const
{
    return operation_registry_.getOperationSnapshot(operation_id);
}

RuntimeController::LateResolutionValidation RuntimeController::validateLateResolutionUpdate(const execution::AuthoritativeExecutionUpdate& update) const
{
    const execution::ExecutionResult& result = update.result();

    const auto validation_result = [](LateResolutionReason reason, bool coordination_hold_required, const Operation* operation = nullptr)
        {
            return LateResolutionValidation{
                reason,
                coordination_hold_required,
                operation
            };
        };

    // Step 1: Validate the reported execution outcome.
    // A cast to an invalid enum value must not pass validation.
    switch (result.outcome())
    {
        case execution::ExecutionOutcome::CONFIRMED_SUCCESS:
        case execution::ExecutionOutcome::CONFIRMED_FAILURE:
        case execution::ExecutionOutcome::PENDING:
        case execution::ExecutionOutcome::UNKNOWN:
            break;

        default:
            return validation_result(
                LateResolutionReason::EXECUTION_OUTCOME_INVALID,
                false
            );
    }

    if (!isRecognizedExecutionEffectDisposition(result.effectDisposition()))
    {
           return validation_result(LateResolutionReason::INTERNAL_COORDINATION_FAILURE, true);
    }

    // Step 2: Find the registered Operation.
    const Operation* operation = static_cast<const OperationRegistry&>(operation_registry_).findOperation(result.operationId());

    if (operation == nullptr)
    {
        return validation_result(
            LateResolutionReason::OPERATION_NOT_REGISTERED,
            false
        );
    }

    // Step 3: Verify the exact Operation identity.
    if (operation->getOperationId() != result.operationId())
    {
        return validation_result(
            LateResolutionReason::INTERNAL_COORDINATION_FAILURE,
            true,
            operation
        );
    }

    // Step 4: Validate lifecycle eligibility.
    const LifecycleState lifecycle_state = operation->getLifecycleState();

    if (lifecycle_state == LifecycleState::COMPLETED || lifecycle_state == LifecycleState::FAILED)
    {
        return validation_result(
            LateResolutionReason::OPERATION_ALREADY_TERMINAL,
            false,
            operation
        );
    }

    if (lifecycle_state != LifecycleState::UNRESOLVED)
    {
        return validation_result(
            LateResolutionReason::OPERATION_NOT_ELIGIBLE,
            false,
            operation
        );
    }

    // Step 5: Find the Operation's retained processing record.
    const auto processing_record_iterator = operation_processing_records_.find(result.operationId().getValue());

    if (processing_record_iterator == operation_processing_records_.end())
    {
        return validation_result(
            LateResolutionReason::PROCESSING_RECORD_MISSING,
            true,
            operation
        );
    }

    const OperationProcessingRecord& processing_record = processing_record_iterator->second;

    // Step 6: Automatic reconciliation must already be exhausted.
    if (!processing_record.automatic_reconciliation_exhausted)
    {
        return validation_result(
            LateResolutionReason::RECONCILIATION_NOT_EXHAUSTED,
            true,
            operation
        );
    }

    // Step 7: The retained reconciliation target must match exactly.
    if (!processing_record.reconciliation_attempt_id.has_value() || processing_record.reconciliation_attempt_id.value() != result.attemptId())
    {
        return validation_result(
            LateResolutionReason::RETAINED_ATTEMPT_MISMATCH,
            true,
            operation
        );
    }

    // Step 8: Retrieve the exact Attempt.
    const std::optional<ExecutionAttemptSnapshot> attempt = operation->findAttempt(result.attemptId());

    if (!attempt.has_value())
    {
        return validation_result(
            LateResolutionReason::ATTEMPT_NOT_FOUND,
            true,
            operation
        );
    }

    // Step 9: Verify the Attempt's Operation association.
    if (attempt->operation_id != result.operationId())
    {
        return validation_result(
            LateResolutionReason::INTERNAL_COORDINATION_FAILURE,
            true,
            operation
        );
    }

    // Step 10: Verify that the retained Attempt is the latest Attempt.
    const OperationSnapshot operation_snapshot = operation->createSnapshot();

    if (operation_snapshot.attempts.empty())
    {
        return validation_result(
            LateResolutionReason::INTERNAL_COORDINATION_FAILURE,
            true,
            operation
        );
    }

    if (operation_snapshot.attempts.back().attempt_id != result.attemptId())
    {
        return validation_result(
            LateResolutionReason::ATTEMPT_NOT_LATEST,
            true,
            operation
        );
    }

    // Step 11: Validate one of the two permitted unresolved shapes.
    const bool unresolved_execution = (attempt->status == ExecutionStatus::PENDING || attempt->status == ExecutionStatus::UNKNOWN) &&
        !attempt->verification_outcome.has_value();

    const bool unresolved_verification =
        attempt->status == ExecutionStatus::SUCCEEDED &&
        attempt->verification_outcome.has_value() &&
        (*attempt->verification_outcome == verification::VerificationOutcome::UNABLE_TO_VERIFY ||
         *attempt->verification_outcome == verification::VerificationOutcome::ERROR);

    if (!unresolved_execution && !unresolved_verification)
    {
        return validation_result(
            LateResolutionReason::ATTEMPT_STATE_INVALID,
            true,
            operation
        );
    }

    // Step 12: Validate compatibility between the existing Attempt
    // and the newly reported execution outcome.
    if (unresolved_execution)
    {
        if (result.outcome() == execution::ExecutionOutcome::PENDING || result.outcome() == execution::ExecutionOutcome::UNKNOWN)
        {
            // This is a recognized but non-final update.
            // It does not establish execution success or failure.
            return validation_result(
                LateResolutionReason::NONTERMINAL_EXECUTION_OUTCOME,
                false,
                operation
            );
        }

        // CONFIRMED_SUCCESS and CONFIRMED_FAILURE are compatible
        // with an Attempt whose execution outcome is unresolved.
        return validation_result(
            LateResolutionReason::NONE,
            false,
            operation
        );
    }

    // An Attempt already confirmed as SUCCEEDED cannot be changed
    // to PENDING, UNKNOWN or FAILED by a late update.
    if (result.outcome() != execution::ExecutionOutcome::CONFIRMED_SUCCESS)
    {
        return validation_result(
            LateResolutionReason::CONTRADICTORY_EXECUTION_UPDATE,
            true,
            operation
        );
    }

    return validation_result(
        LateResolutionReason::NONE,
        false,
        operation
    );
}

LateResolutionResult RuntimeController::resolveUnresolvedOperation(const execution::AuthoritativeExecutionUpdate& update)
{
    const execution::ExecutionResult& execution_result = update.result();

    const OperationId& operation_id = execution_result.operationId();
    const AttemptId& attempt_id = execution_result.attemptId();

    const auto make_result = [&](LateResolutionStatus status,
                                 LateResolutionReason reason,
                                 std::optional<LifecycleState> resulting_state = std::nullopt)
    {
        return LateResolutionResult{
            status,
            reason,
            operation_id,
            attempt_id,
            resulting_state
        };
    };

    // Any inability to establish a reliable result activates
    // the Runtime Coordination Hold.
    const auto coordination_failure = [&]()
    {
        try
        {
            (void)activateRuntimeCoordinationHold(
                "Runtime coordination failure while processing late authoritative update for Operation " +
                operation_id.getValue() +
                ", Attempt " +
                attempt_id.getValue() + "."
            );
        }
        catch (...)
        {
            // Preserve the local safety latch even if hold
            // registration itself throws.
            runtime_coordination_hold_active_ = true;
        }

        return make_result(
            LateResolutionStatus::COORDINATION_HOLD_ACTIVE,
            LateResolutionReason::INTERNAL_COORDINATION_FAILURE
        );
    };

    // Retain and submit a terminal late-resolution warning.
    //
    // The exact PendingEvent and EventId are retained before submission.
    // A temporary submission failure or exception must never cause
    // Runtime to generate a replacement EventId.
    //
    // Returns:
    //   true  - the warning is safely retained and its state is known
    //           or safely retryable.
    //   false - Runtime cannot establish reliable warning tracking;
    //           the caller must activate the Coordination Hold.

    const auto retainAndSubmitLateResolutionWarning =
        [&](const OperationId& warning_operation_id,
            const AttemptId& warning_attempt_id,
            std::uint32_t warning_attempt_number,
            execution::ExecutionOutcome execution_outcome,
            verification::VerificationOutcome verification_outcome,
            LifecycleState resulting_lifecycle_state) -> bool
    {
        std::string warning_key;

        try
        {
            warning_key = warning_operation_id.getValue();
        }
        catch (...)
        {
            return false;
        }

        // A terminal Operation must have at most one retained
        // late-resolution warning.
        if (pending_late_resolution_warnings_.find(warning_key) != pending_late_resolution_warnings_.end())
        {
            return false;
        }

        // Create the Event exactly once.
        std::optional<PendingEvent> pending_event;

        try
        {
            EventData event_data{
                EventDomain::DIAGNOSTIC,
                EventSource::RUNTIME_CONTROLLER,
                LateResolutionWarningEvent{
                    warning_operation_id,
                    warning_attempt_id,
                    warning_attempt_number,
                    execution_outcome,
                    verification_outcome,
                    resulting_lifecycle_state
                }
            };

            pending_event.emplace(event_logger_service_.createEvent(std::move(event_data)));
        }
        catch (...)
        {
            return false;
        }

        // Retain the exact PendingEvent in Runtime-owned storage.
        decltype(pending_late_resolution_warnings_)::iterator warning_iterator;

        try
        {
            const auto insertion_result = pending_late_resolution_warnings_.try_emplace(warning_key, PendingLateResolutionWarning{std::move(*pending_event)});

            if (!insertion_result.second)
            {
                return false;
            }

            warning_iterator = insertion_result.first;
        }
        catch (...)
        {
            return false;
        }

        // Establish deterministic processing order.
        // If this fails, roll back the map insertion so the two
        // containers cannot become inconsistent.
        try
        {
            pending_late_resolution_warning_order_.push_back(warning_key);
        }
        catch (...)
        {
            pending_late_resolution_warnings_.erase(warning_iterator);
            return false;
        }

        PendingLateResolutionWarning& warning = warning_iterator->second;

        // Submit the retained event.
        EventSubmissionResult submission_result{EventSubmissionStatus::SUBMISSION_FAILED};

        try
        {
            submission_result = event_logger_service_.submit(warning.event);
        }
        catch (...)
        {
            // Submission outcome is uncertain.
            // Retain the exact event and retry it later.
            warning.state = LateResolutionWarningState::SUBMISSION_REQUIRED;
            return true;
        }

        switch (submission_result.status)
        {
            case EventSubmissionStatus::QUEUED:
            case EventSubmissionStatus::ALREADY_QUEUED:
            {
                warning.state = LateResolutionWarningState::APPEND_PENDING;
                return true;
            }

            case EventSubmissionStatus::SUBMISSION_FAILED:
            {
                // Temporary failure: retry the same PendingEvent.
                warning.state = LateResolutionWarningState::SUBMISSION_REQUIRED;
                return true;
            }

            case EventSubmissionStatus::ALREADY_APPENDED:
            {
                EventCompletionStatus completion_status{EventCompletionStatus::NOT_FOUND};

                try
                {
                    completion_status = event_logger_service_.getCompletionStatus(warning.event.getEventId());
                }
                catch (...)
                {
                    warning.state = LateResolutionWarningState::LOGGER_STATE_ERROR;
                    return false;
                }

                if (completion_status == EventCompletionStatus::APPENDED)
                {
                    warning.state = LateResolutionWarningState::APPEND_CONFIRMED;
                    return true;
                }

                // ALREADY_APPENDED must agree with the completion
                // source. Any other result is an inconsistent state.
                warning.state = LateResolutionWarningState::LOGGER_STATE_ERROR;
                return false;
            }

            case EventSubmissionStatus::INVALID_EVENT:
            case EventSubmissionStatus::EVENT_ID_CONFLICT:
            {
                warning.state = LateResolutionWarningState::TERMINAL_FAILURE;
                return false;
            }

            default:
            {
                warning.state = LateResolutionWarningState::LOGGER_STATE_ERROR;
                return false;
            }
        }
    };

    // Step 1: Validate the late update.

    LateResolutionValidation validation;

    try
    {
        validation = validateLateResolutionUpdate(update);
    }
    catch (...)
    {
        return coordination_failure();
    }

    if (validation.coordination_hold_required)
    {
        return coordination_failure();
    }

    if (validation.reason != LateResolutionReason::NONE)
    {
        if (validation.reason == LateResolutionReason::NONTERMINAL_EXECUTION_OUTCOME)
        {
            return make_result(
                LateResolutionStatus::RETAINED_UNRESOLVED,
                validation.reason,
                LifecycleState::UNRESOLVED
            );
        }

        return make_result(
            LateResolutionStatus::REJECTED,
            validation.reason
        );
    }

    // Step 2: Retrieve the mutable registered Operation.

    Operation* operation = nullptr;

    try
    {
        operation = operation_registry_.findOperation(operation_id);
    }
    catch (...)
    {
        return coordination_failure();
    }

    if (operation == nullptr)
    {
        return coordination_failure();
    }

    // Step 3: Retrieve and validate the exact Attempt.

    std::optional<ExecutionAttemptSnapshot> attempt;

    try
    {
        attempt.reset();

        const auto found_attempt = operation->findAttempt(attempt_id);

        if (found_attempt.has_value())
        {
           attempt.emplace(std::move(found_attempt.value()));
        }
    }
    catch (...)
    {
        return coordination_failure();
    }

    if (!attempt.has_value() || attempt->operation_id != operation_id || attempt->attempt_id != attempt_id)
    {
        return coordination_failure();
    }

    const std::uint32_t attempt_number = attempt->attempt_number;

    const bool execution_unresolved =
        (attempt->status == ExecutionStatus::PENDING ||
         attempt->status == ExecutionStatus::UNKNOWN) &&
         !attempt->verification_outcome.has_value();

    const bool verification_unresolved = attempt->status == ExecutionStatus::SUCCEEDED && attempt->verification_outcome.has_value() &&
        (*attempt->verification_outcome == verification::VerificationOutcome::UNABLE_TO_VERIFY ||
         *attempt->verification_outcome == verification::VerificationOutcome::ERROR);

    if (!execution_unresolved && !verification_unresolved)
    {
        return coordination_failure();
    }

    // Step 4: Process a late confirmed execution failure.
    //
    // This path applies only to an execution-unresolved Attempt.
    // A previously SUCCEEDED Attempt must never be downgraded.

    if (execution_result.outcome() == execution::ExecutionOutcome::CONFIRMED_FAILURE)
    {
        if (!execution_unresolved)
        {
            return coordination_failure();
        }

        const auto retry_safety = assessRetrySafety(execution_result, execution::ExecutionOutcome::CONFIRMED_FAILURE);

        if (!retry_safety.has_value() || execution_result.operationId() != operation_id || execution_result.attemptId() != attempt_id)
        {
            return coordination_failure();
        }

        // 4.1 Retain the confirmed execution failure.

        AttemptStatusUpdateAuthorization failure_authorization{
            operation_id,
            attempt_id,
            attempt->status,
            ExecutionStatus::FAILED
        };

        AttemptUpdateResult failure_update;

        try
        {
            failure_update = operation->tryUpdateAttemptStatus(failure_authorization);
        }
        catch (...)
        {
            return coordination_failure();
        }

        if (failure_update != AttemptUpdateResult::UPDATED)
        {
            return coordination_failure();
        }

        // 4.2 Mark verification as NOT_APPLICABLE.
        //
        // A confirmed execution failure is not a successful execution
        // whose expected postcondition needs to be verified.

        VerificationStatusUpdateAuthorization not_applicable_authorization{
            operation_id,
            attempt_id,
            std::optional<verification::VerificationOutcome>{},
            verification::VerificationOutcome::NOT_APPLICABLE
        };

        VerificationOutcomeUpdateResult verification_update;

        try
        {
            verification_update = operation->tryUpdateVerificationOutcome(not_applicable_authorization);
        }
        catch (...)
        {
            return coordination_failure();
        }

        if (verification_update != VerificationOutcomeUpdateResult::UPDATED)
        {
            return coordination_failure();
        }

        // 4.3 Verify the retained Attempt state.

        std::optional<ExecutionAttemptSnapshot> failed_attempt;

        try
        {
            failed_attempt.reset();

            const auto found_failed_attempt = operation->findAttempt(attempt_id);

            if (found_failed_attempt.has_value())
            {
                failed_attempt.emplace(std::move(found_failed_attempt.value()));
            }
        }
        catch (...)
        {
            return coordination_failure();
        }

        if (!failed_attempt.has_value() ||
            failed_attempt->operation_id != operation_id ||
            failed_attempt->attempt_id != attempt_id ||
            failed_attempt->attempt_number != attempt_number ||
            failed_attempt->status != ExecutionStatus::FAILED ||
            !failed_attempt->verification_outcome.has_value() ||
            *failed_attempt->verification_outcome != verification::VerificationOutcome::NOT_APPLICABLE)
        {
            return coordination_failure();
        }

        // 4.4 Transition UNRESOLVED -> RECOVERING.

        LifecycleAuthorization recovering_authorization{
            operation_id,
            LifecycleState::UNRESOLVED,
            LifecycleState::RECOVERING
        };

        LifecycleTransitionResult recovering_transition;

        try
        {
            recovering_transition = operation->tryTransitionLifecycleState(recovering_authorization);
        }
        catch (...)
        {
            return coordination_failure();
        }

        if (recovering_transition != LifecycleTransitionResult::TRANSITIONED)
        {
            return coordination_failure();
        }

        try
        {
            if (operation->getLifecycleState() != LifecycleState::RECOVERING)
            {
                return coordination_failure();
            }
        }
        catch (...)
        {
            return coordination_failure();
        }

        // 4.5 Validate the cumulative Attempt count.

        std::uint32_t attempts_used = 0;

        try
        {
            const std::size_t attempt_count = operation->getAttemptCount();

            if (attempt_count == 0 || attempt_count != static_cast<std::size_t>(attempt_number))
            {
                return coordination_failure();
            }

            attempts_used = static_cast<std::uint32_t>(attempt_count);
        }
        catch (...)
        {
            return coordination_failure();
        }

        // 4.6 Evaluate the confirmed failure.
        // Retry safety is derived from the authoritative ExecutionResult.
        // The current Runtime path requires Recovery Policy to reject retry;
       // approved-retry execution is not implemented yet.

        std::optional<recovery::RecoveryDecision> recovery_decision;

        try
        {
            const recovery::RecoveryDecisionContext recovery_context{
                recovery::RecoveryFailureClass::CONFIRMED_EXECUTION_FAILURE,
                *retry_safety,
                attempts_used
            };

            recovery_decision.emplace(recovery_policy_.evaluate(recovery_context));
        }
        catch (...)
        {
            return coordination_failure();
        }

        if (!recovery_decision.has_value() || recovery_decision->decisionType() != recovery::RecoveryDecisionType::RETRY_REJECTED)
        {
            return coordination_failure();
        }

        // 4.7 Finalize the Operation as FAILED.

        LifecycleAuthorization failed_authorization{
            operation_id,
            LifecycleState::RECOVERING,
            LifecycleState::FAILED,
            OperationFailureKind::RECOVERY_NOT_PERMITTED,
            "Recovery Policy rejected retry after late confirmed execution failure."
        };

        LifecycleTransitionResult failed_transition;

        try
        {
            failed_transition = operation->tryTransitionLifecycleState(failed_authorization);
        }
        catch (...)
        {
            return coordination_failure();
        }

        if (failed_transition != LifecycleTransitionResult::TRANSITIONED)
        {
            return coordination_failure();
        }

        // 4.8 Verify the terminal Operation and Attempt postconditions.

        std::optional<OperationSnapshot> terminal_snapshot;
        std::optional<ExecutionAttemptSnapshot> final_attempt;

        try
        {
            terminal_snapshot.emplace(operation->createSnapshot());

            final_attempt.reset();

            const auto found_final_attempt = operation->findAttempt(attempt_id);

            if (found_final_attempt.has_value())
            {
                final_attempt.emplace(std::move(found_final_attempt.value()));
            }
        }
        catch (...)
        {
            return coordination_failure();
        }

        if (!terminal_snapshot.has_value() ||
            terminal_snapshot->lifecycle_state != LifecycleState::FAILED ||
            !terminal_snapshot->failure_kind.has_value() ||
            *terminal_snapshot->failure_kind != OperationFailureKind::RECOVERY_NOT_PERMITTED ||
            !terminal_snapshot->failure_detail.has_value() ||
            terminal_snapshot->failure_detail->empty())
        {
            return coordination_failure();
        }

        if (!final_attempt.has_value() ||
            final_attempt->operation_id != operation_id ||
            final_attempt->attempt_id != attempt_id ||
            final_attempt->attempt_number != attempt_number ||
            final_attempt->status != ExecutionStatus::FAILED ||
            !final_attempt->verification_outcome.has_value() ||
            *final_attempt->verification_outcome != verification::VerificationOutcome::NOT_APPLICABLE)
        {
            return coordination_failure();
        }

        // 4.9 Retain and submit the terminal late-resolution warning.

        if (!ensureLateResolutionCooldown(operation_id))
        {
            return coordination_failure();
        }

        if (!retainAndSubmitLateResolutionWarning(
                operation_id,
                attempt_id,
                final_attempt->attempt_number,
                execution::ExecutionOutcome::CONFIRMED_FAILURE,
                verification::VerificationOutcome::NOT_APPLICABLE,
                LifecycleState::FAILED))
        {
            return coordination_failure();
        }

          return make_result(
            LateResolutionStatus::PROCESSED,
            LateResolutionReason::NONE,
            LifecycleState::FAILED
        );
    }


    // Step 5: Validate the expected outcome and evidence.

    std::shared_ptr<const common::ValidatedExpectedOutcome> expected_outcome;

    try
    {
        expected_outcome = operation->getValidatedExpectedOutcome();
    }
    catch (...)
    {
        return coordination_failure();
    }

    if (!expected_outcome || !execution_result.evidence())
    {
        return coordination_failure();
    }

    // Step 6: Retain confirmed execution success.
    //
    // An already-SUCCEEDED Attempt must never be downgraded
    // or redundantly updated.

    if (execution_unresolved)
    {
        AttemptStatusUpdateAuthorization authorization{
            operation_id,
            attempt_id,
            attempt->status,
            ExecutionStatus::SUCCEEDED
        };

        AttemptUpdateResult update_result;

        try
        {
            update_result = operation->tryUpdateAttemptStatus(authorization);
        }
        catch (...)
        {
            return coordination_failure();
        }

        if (update_result != AttemptUpdateResult::UPDATED)
        {
            return coordination_failure();
        }
    }

    // Validate the retained execution status before verification.
    std::optional<ExecutionAttemptSnapshot> succeeded_attempt;

    try
    {

         succeeded_attempt.reset();

         const auto found_succeeded_attempt = operation->findAttempt(attempt_id);

         if (found_succeeded_attempt.has_value())
         {
            succeeded_attempt.emplace(std::move(found_succeeded_attempt.value()));
         }
    }
    catch (...)
    {
        return coordination_failure();
    }

    if (!succeeded_attempt.has_value() ||
        succeeded_attempt->operation_id != operation_id ||
        succeeded_attempt->attempt_id != attempt_id ||
        succeeded_attempt->attempt_number != attempt_number ||
        succeeded_attempt->status != ExecutionStatus::SUCCEEDED)
    {
        return coordination_failure();
    }

    // Step 7: Invoke the Environment Verifier.
    //
    // A verifier exception becomes ERROR. It does not change
    // the already-confirmed execution status.

    verification::VerificationResult verification_result = [&]()
    {
        try
        {
            return environment_integration_->verifier().verify(
                operation_id,
                attempt_id,
                *expected_outcome,
                execution_result.evidence()
            );
        }
        catch (...)
        {
            return verification::VerificationResult{
                operation_id,
                attempt_id,
                verification::VerificationOutcome::ERROR
            };
        }
    }();

    // Step 8: Validate the verifier's identity and outcome.

    if (verification_result.operationId() != operation_id || verification_result.attemptId() != attempt_id)
    {
        return coordination_failure();
    }

    switch (verification_result.outcome())
    {
        case verification::VerificationOutcome::MATCH:
        case verification::VerificationOutcome::MISMATCH:
        case verification::VerificationOutcome::UNABLE_TO_VERIFY:
        case verification::VerificationOutcome::ERROR:
            break;

        case verification::VerificationOutcome::NOT_APPLICABLE:
        default:
            return coordination_failure();
    }

    // Step 9: Retain the verification outcome.
    //
    // For an execution-unresolved Attempt, the expected previous
    // outcome is empty.
    //
    // For a verification-unresolved Attempt, the previous
    // UNABLE_TO_VERIFY or ERROR outcome is explicitly supplied.

    VerificationStatusUpdateAuthorization verification_authorization{
        operation_id,
        attempt_id,
        attempt->verification_outcome,
        verification_result.outcome()
    };

    VerificationOutcomeUpdateResult verification_update;

    try
    {
        verification_update = operation->tryUpdateVerificationOutcome(verification_authorization);
    }
    catch (...)
    {
        return coordination_failure();
    }

    if (verification_update != VerificationOutcomeUpdateResult::UPDATED)
    {
        return coordination_failure();
    }

    // Validate the retained Attempt after the verification update.
    std::optional<ExecutionAttemptSnapshot> verified_attempt;

    try
    {
      verified_attempt.reset();

      const auto found_verified_attempt = operation->findAttempt(attempt_id);

      if (found_verified_attempt.has_value())
      {
         verified_attempt.emplace(std::move(found_verified_attempt.value()));
      }
    }
    catch (...)
    {
        return coordination_failure();
    }

    if (!verified_attempt.has_value() ||
        verified_attempt->operation_id != operation_id ||
        verified_attempt->attempt_id != attempt_id ||
        verified_attempt->attempt_number != attempt_number ||
        verified_attempt->status != ExecutionStatus::SUCCEEDED ||
        !verified_attempt->verification_outcome.has_value() ||
        *verified_attempt->verification_outcome != verification_result.outcome())
    {
        return coordination_failure();
    }

    // Step 10: Preserve unresolved lifecycle for outcomes that
    // still do not establish the expected postcondition.

    if (verification_result.outcome() == verification::VerificationOutcome::UNABLE_TO_VERIFY ||
        verification_result.outcome() == verification::VerificationOutcome::ERROR)
    {
        return make_result(
            LateResolutionStatus::RETAINED_UNRESOLVED,
            LateResolutionReason::NONE,
            LifecycleState::UNRESOLVED
        );
    }

    // Step 11: Enter VERIFYING.
    //
    // This transition is permitted from UNRESOLVED.

    LifecycleAuthorization verifying_authorization{
        operation_id,
        LifecycleState::UNRESOLVED,
        LifecycleState::VERIFYING
    };

    LifecycleTransitionResult verifying_transition;

    try
    {
        verifying_transition = operation->tryTransitionLifecycleState(verifying_authorization);
    }
    catch (...)
    {
        return coordination_failure();
    }

    if (verifying_transition != LifecycleTransitionResult::TRANSITIONED)
    {
        return coordination_failure();
    }

    try
    {
        if (operation->getLifecycleState() != LifecycleState::VERIFYING)
        {
            return coordination_failure();
        }
    }
    catch (...)
    {
        return coordination_failure();
    }

    // Step 11A: MATCH completes the logical Operation.-

    if (verification_result.outcome() == verification::VerificationOutcome::MATCH)
    {
        LifecycleAuthorization completion_authorization{
            operation_id,
            LifecycleState::VERIFYING,
            LifecycleState::COMPLETED
        };

        LifecycleTransitionResult completion_transition;

        try
        {
            completion_transition = operation->tryTransitionLifecycleState(completion_authorization);
        }
        catch (...)
        {
            return coordination_failure();
        }

        if (completion_transition != LifecycleTransitionResult::TRANSITIONED)
        {
            return coordination_failure();
        }

        std::optional<ExecutionAttemptSnapshot> final_attempt;

        try
        {
            final_attempt.reset();

            const auto found_final_attempt = operation->findAttempt(attempt_id);

            if (found_final_attempt.has_value())
            {
              final_attempt.emplace(std::move(found_final_attempt.value()));
            }

            if (operation->getLifecycleState() != LifecycleState::COMPLETED)
            {
                return coordination_failure();
            }
        }
        catch (...)
        {
            return coordination_failure();
        }

        if (!final_attempt.has_value() ||
            final_attempt->operation_id != operation_id ||
            final_attempt->attempt_id != attempt_id ||
            final_attempt->attempt_number != attempt_number ||
            final_attempt->status != ExecutionStatus::SUCCEEDED ||
            !final_attempt->verification_outcome.has_value() ||
            *final_attempt->verification_outcome != verification::VerificationOutcome::MATCH)
        {
            return coordination_failure();
        }

        // Retain and submit the terminal late-resolution warning.

        if (!ensureLateResolutionCooldown(operation_id))
        {
            return coordination_failure();
        }

        if (!retainAndSubmitLateResolutionWarning(
                operation_id,
                attempt_id,
                final_attempt->attempt_number,
                execution::ExecutionOutcome::CONFIRMED_SUCCESS,
                verification::VerificationOutcome::MATCH,
                LifecycleState::COMPLETED))
        {
            return coordination_failure();
        }

        return make_result(
            LateResolutionStatus::PROCESSED,
            LateResolutionReason::NONE,
            LifecycleState::COMPLETED
        );
    }

    // Step 11B: MISMATCH enters recovery evaluation.
    //
    // Execution remains SUCCEEDED. Retry safety is assessed from
    // the authoritative ExecutionResult. Approved-retry execution
    // is not implemented yet, so no new Attempt may be created here.

    const auto retry_safety = assessRetrySafety(execution_result, execution::ExecutionOutcome::CONFIRMED_SUCCESS);

    if (!retry_safety.has_value() || execution_result.operationId() != operation_id || execution_result.attemptId() != attempt_id)
    {
       return coordination_failure();
    }

    LifecycleAuthorization recovering_authorization{
        operation_id,
        LifecycleState::VERIFYING,
        LifecycleState::RECOVERING
    };

    LifecycleTransitionResult recovering_transition;

    try
    {
        recovering_transition = operation->tryTransitionLifecycleState(recovering_authorization);
    }
    catch (...)
    {
        return coordination_failure();
    }

    if (recovering_transition != LifecycleTransitionResult::TRANSITIONED)
    {
        return coordination_failure();
    }

    std::uint32_t attempts_used = 0;

    try
    {
        const std::size_t attempt_count = operation->getAttemptCount();

        if (attempt_count == 0 || attempt_count != static_cast<std::size_t>(attempt_number))
        {
            return coordination_failure();
        }

        attempts_used = static_cast<std::uint32_t>(attempt_count);
    }
    catch (...)
    {
        return coordination_failure();
    }

    std::optional<recovery::RecoveryDecision> recovery_decision;

    try
    {
        const recovery::RecoveryDecisionContext recovery_context{
            recovery::RecoveryFailureClass::OUTCOME_MISMATCH,
            *retry_safety,
            attempts_used
        };

        recovery_decision.emplace(recovery_policy_.evaluate(recovery_context));
    }
    catch (...)
    {
        return coordination_failure();
    }

    if (!recovery_decision.has_value() || recovery_decision->decisionType() != recovery::RecoveryDecisionType::RETRY_REJECTED)
    {
        return coordination_failure();
    }

    // Retry is rejected. Preserve the successful execution and
    // mismatch evidence, and finalize the logical Operation.
    LifecycleAuthorization failed_authorization{
        operation_id,
        LifecycleState::RECOVERING,
        LifecycleState::FAILED,
        OperationFailureKind::RECOVERY_NOT_PERMITTED,
        "Recovery Policy rejected retry after late verification MISMATCH."
    };

    LifecycleTransitionResult failed_transition;

    try
    {
        failed_transition = operation->tryTransitionLifecycleState(failed_authorization);
    }
    catch (...)
    {
        return coordination_failure();
    }

    if (failed_transition != LifecycleTransitionResult::TRANSITIONED)
    {
        return coordination_failure();
    }

    std::optional<ExecutionAttemptSnapshot> final_attempt;

    try
    {
        final_attempt.reset();

        const auto found_final_attempt = operation->findAttempt(attempt_id);

        if (found_final_attempt.has_value())
        {
           final_attempt.emplace(std::move(found_final_attempt.value()));
        }

        if (operation->getLifecycleState() != LifecycleState::FAILED)
        {
            return coordination_failure();
        }
    }
    catch (...)
    {
        return coordination_failure();
    }

    if (!final_attempt.has_value() ||
        final_attempt->operation_id != operation_id ||
        final_attempt->attempt_id != attempt_id ||
        final_attempt->attempt_number != attempt_number ||
        final_attempt->status != ExecutionStatus::SUCCEEDED ||
        !final_attempt->verification_outcome.has_value() ||
        *final_attempt->verification_outcome != verification::VerificationOutcome::MISMATCH)
    {
        return coordination_failure();
    }

    // Retain and submit the terminal late-resolution warning.

    if (!ensureLateResolutionCooldown(operation_id))
        {
            return coordination_failure();
        }

    if (!retainAndSubmitLateResolutionWarning(
            operation_id,
            attempt_id,
            final_attempt->attempt_number,
            execution::ExecutionOutcome::CONFIRMED_SUCCESS,
            verification::VerificationOutcome::MISMATCH,
            LifecycleState::FAILED))
    {
        return coordination_failure();
    }

    return make_result(
        LateResolutionStatus::PROCESSED,
        LateResolutionReason::NONE,
        LifecycleState::FAILED
    );
}

RestrictionRegistrationResult RuntimeController::activateRuntimeCoordinationHold(const std::string& reason)
{
    // The local safety latch is activated first.
    // It remains active regardless of Logger or Registry outcomes.
    runtime_coordination_hold_active_ = true;

    bool new_restriction_id = false;

    // Generate the identifier only once.
    // Retain it even if registration becomes pending or throws.
    if (!runtime_coordination_restriction_id_.has_value())
    {
        runtime_coordination_restriction_id_.emplace(identifier_provider_.nextRestrictionId());

        new_restriction_id = true;
    }

    // If this is a retry, first resolve the existing Registry
    // transaction instead of submitting another registration.
    if (!new_restriction_id)
    {
        const RestrictionEventTransactionResolutionResult resolution = restriction_registry_.resolvePendingEventTransactions();

        for (const auto& unresolved : resolution.unresolved_transactions)
        {
            if (unresolved.restriction_id == runtime_coordination_restriction_id_.value())
            {
                // The original transaction remains unresolved.
                // Do not create another transaction for this ID.
                return RestrictionRegistrationResult::PENDING;
            }
        }

        // A successful resolution may have committed the record.
        const std::optional<RestrictionSnapshot> existing = restriction_registry_.getRestriction(runtime_coordination_restriction_id_.value());

        if (existing.has_value())
        {
            // Only our expected active, non-expiring restriction
            // satisfies this coordination hold.
            if (existing->restriction_type != RestrictionType::RUNTIME_COORDINATION ||
                existing->status != RestrictionStatus::ACTIVE || existing->expires_at.has_value())
            {
                return RestrictionRegistrationResult::AUTHORIZATION_MISMATCH;
            }

            return RestrictionRegistrationResult::REGISTERED;
        }
    }

    // No committed record or unresolved transaction exists for
    // this ID. A new authorization may safely be created.
    RestrictionActivationAuthorization authorization(runtime_coordination_restriction_id_.value(), RestrictionType::RUNTIME_COORDINATION, std::nullopt, reason);

    return restriction_registry_.registerRestriction(authorization);
}

RuntimeController::RegisteredOperationScanResult RuntimeController::scanRegisteredOperationsForUnresolved() const noexcept
{
    try
    {
        // The processing map must account for every registered Operation.
        if (operation_processing_records_.size() != operation_registry_.size())
        {
            return RegisteredOperationScanResult::INVARIANT_FAILURE;
        }

        bool unresolved_operation_found = false;

        // Validate every processing record against the authoritative Registry.
        for (const auto& [operation_key, processing_record] : operation_processing_records_)
        {
            (void)processing_record;

            if (operation_key.empty())
            {
                return RegisteredOperationScanResult::INVARIANT_FAILURE;
            }

            const OperationId operation_id{operation_key};

            const std::optional<OperationSnapshot> snapshot = operation_registry_.getOperationSnapshot(operation_id);

            if (!snapshot.has_value())
            {
                return RegisteredOperationScanResult::INVARIANT_FAILURE;
            }

            if (snapshot->operation_id != operation_id)
            {
                return RegisteredOperationScanResult::INVARIANT_FAILURE;
            }

            // Validate the lifecycle value and detect unresolved Operations.
            switch (snapshot->lifecycle_state)
            {
                case LifecycleState::IDLE:
                case LifecycleState::VALIDATING:
                case LifecycleState::READY:
                case LifecycleState::EXECUTING:
                case LifecycleState::VERIFYING:
                case LifecycleState::RECONCILING:
                case LifecycleState::RECOVERING:
                case LifecycleState::COMPLETED:
                case LifecycleState::FAILED:
                {
                    break;
                }

                case LifecycleState::UNRESOLVED:
                {
                    unresolved_operation_found = true;
                    break;
                }

                default:
                {
                    return RegisteredOperationScanResult::INVARIANT_FAILURE;
                }
            }
        }

        if (unresolved_operation_found)
        {
            return RegisteredOperationScanResult::UNRESOLVED_OPERATION_PRESENT;
        }

        return RegisteredOperationScanResult::CLEAR;
    }
    catch (...)
    {
        // An exception prevents us from establishing the complete
        // authoritative Operation state. Never interpret it as CLEAR.
        return RegisteredOperationScanResult::INVARIANT_FAILURE;
    }
}

RuntimeController::UnresolvedOperationHoldReleaseValidationResult RuntimeController::validateUnresolvedOperationHoldRelease(
    const RestrictionEventTransactionResolutionResult& resolution) const noexcept
{
    try
    {
        // A retained local hold must have an identity.
        if (!unresolved_operation_hold_active_ ||
            !unresolved_operation_restriction_id_.has_value())
        {
            return UnresolvedOperationHoldReleaseValidationResult::INVARIANT_FAILURE;
        }

        // First establish that no registered Operation remains unresolved.
        const RegisteredOperationScanResult scan_result = scanRegisteredOperationsForUnresolved();

        switch (scan_result)
        {
            case RegisteredOperationScanResult::CLEAR:
                break;

            case RegisteredOperationScanResult::UNRESOLVED_OPERATION_PRESENT:
                return UnresolvedOperationHoldReleaseValidationResult::DEFERRED;

            case RegisteredOperationScanResult::INVARIANT_FAILURE:
            default:
                return UnresolvedOperationHoldReleaseValidationResult::INVARIANT_FAILURE;
        }

        const TimePoint assessment_time = clock_.now();

        // Every retained late-resolution cooldown must be registered
        // and independently verifiable in the Restriction Registry.
        for (const auto& [operation_key, cooldown] : late_resolution_cooldowns_)
        {
            if (operation_key.empty())
            {
                return UnresolvedOperationHoldReleaseValidationResult::INVARIANT_FAILURE;
            }

            const std::optional<RestrictionSnapshot> cooldown_snapshot = restriction_registry_.getRestriction(cooldown.restriction_id);

            if (!cooldown_snapshot.has_value())
            {
                // A missing Registry record is temporarily acceptable only
                // when the original cooldown registration transaction is
                // explicitly retained and has a retryable unresolved issue.
                if (cooldown.state != LateResolutionCooldownState::REGISTRATION_PENDING)
                {
                   return UnresolvedOperationHoldReleaseValidationResult::INVARIANT_FAILURE;
                }

                const auto cooldown_transaction = std::find_if(
                resolution.unresolved_transactions.begin(),
                resolution.unresolved_transactions.end(),
                [&](const RestrictionEventTransactionResolution& transaction)
                {
                   return transaction.restriction_id == cooldown.restriction_id;
                });

                if (cooldown_transaction == resolution.unresolved_transactions.end())
                {
                    return UnresolvedOperationHoldReleaseValidationResult::INVARIANT_FAILURE;
                }

                switch (cooldown_transaction->issue)
                {
                    case RestrictionEventTransactionIssue::PENDING:
                    case RestrictionEventTransactionIssue::OUTCOME_UNKNOWN:
                    case RestrictionEventTransactionIssue::EVENT_NOT_FOUND:
                    {
                         return UnresolvedOperationHoldReleaseValidationResult::DEFERRED;
                    }

                    case RestrictionEventTransactionIssue::SUBMISSION_FAILED:
                    case RestrictionEventTransactionIssue::INVALID_EVENT:
                    case RestrictionEventTransactionIssue::EVENT_ID_CONFLICT:
                    case RestrictionEventTransactionIssue::TERMINAL_FAILURE:
                    case RestrictionEventTransactionIssue::STATE_CONFLICT:
                    default:
                    {
                        return UnresolvedOperationHoldReleaseValidationResult::INVARIANT_FAILURE;
                    }
                }
            }

            if (cooldown.state != LateResolutionCooldownState::REGISTERED)
            {
                return UnresolvedOperationHoldReleaseValidationResult::INVARIANT_FAILURE;
            }

            const bool metadata_matches = cooldown_snapshot->restriction_id == cooldown.restriction_id &&
                cooldown_snapshot->restriction_type == RestrictionType::COOLDOWN &&
                cooldown_snapshot->expires_at.has_value() &&
                cooldown_snapshot->expires_at.value() == cooldown.expires_at &&
                cooldown_snapshot->version != 0;

            if (!metadata_matches)
            {
                return UnresolvedOperationHoldReleaseValidationResult::INVARIANT_FAILURE;
            }

            switch (cooldown_snapshot->status)
            {
                case RestrictionStatus::ACTIVE:
                {
                    // ACTIVE is valid even after the deadline if Registry
                    // expiration assessment or its append transaction
                    // has not yet committed.
                    break;
                }

                case RestrictionStatus::EXPIRED:
                {
                    // An expiration before the retained deadline is invalid.
                    if (assessment_time < cooldown.expires_at)
                    {
                        return UnresolvedOperationHoldReleaseValidationResult::INVARIANT_FAILURE;
                    }

                    break;
                }

                case RestrictionStatus::RELEASED:
                default:
                {
                    return UnresolvedOperationHoldReleaseValidationResult::INVARIANT_FAILURE;
                }
            }
        }

        const RestrictionId& hold_id = unresolved_operation_restriction_id_.value();

        const std::optional<RestrictionSnapshot> hold_snapshot = restriction_registry_.getRestriction(hold_id);

        // Locate any unresolved Registry transaction for the shared hold.
        const auto hold_transaction = std::find_if(
            resolution.unresolved_transactions.begin(),
            resolution.unresolved_transactions.end(),
            [&](const RestrictionEventTransactionResolution& transaction)
            {
                return transaction.restriction_id == hold_id;
            }
        );

        if (!hold_snapshot.has_value())
        {
            // A missing snapshot is acceptable only while the original
            // hold registration transaction remains pending.
            if (unresolved_operation_hold_release_state_ != UnresolvedOperationHoldReleaseState::NOT_REQUESTED)
            {
                return UnresolvedOperationHoldReleaseValidationResult::INVARIANT_FAILURE;
            }

            if (hold_transaction == resolution.unresolved_transactions.end())
            {
                return UnresolvedOperationHoldReleaseValidationResult::INVARIANT_FAILURE;
            }

            switch (hold_transaction->issue)
            {
                case RestrictionEventTransactionIssue::PENDING:
                case RestrictionEventTransactionIssue::OUTCOME_UNKNOWN:
                case RestrictionEventTransactionIssue::EVENT_NOT_FOUND:
                    return UnresolvedOperationHoldReleaseValidationResult::DEFERRED;

                case RestrictionEventTransactionIssue::SUBMISSION_FAILED:
                case RestrictionEventTransactionIssue::INVALID_EVENT:
                case RestrictionEventTransactionIssue::EVENT_ID_CONFLICT:
                case RestrictionEventTransactionIssue::TERMINAL_FAILURE:
                case RestrictionEventTransactionIssue::STATE_CONFLICT:
                default:
                    return UnresolvedOperationHoldReleaseValidationResult::INVARIANT_FAILURE;
            }
        }

        // Validate the identity and non-expiring contract.
        const bool hold_metadata_matches = hold_snapshot->restriction_id == hold_id &&
            hold_snapshot->restriction_type == RestrictionType::UNRESOLVED_OPERATION &&
            !hold_snapshot->expires_at.has_value() &&
            hold_snapshot->version != 0;

        if (!hold_metadata_matches)
        {
            return UnresolvedOperationHoldReleaseValidationResult::INVARIANT_FAILURE;
        }

        switch (unresolved_operation_hold_release_state_)
        {
            case UnresolvedOperationHoldReleaseState::NOT_REQUESTED:
            {
                // Before release initiation, the hold must still be ACTIVE.
                if (hold_snapshot->status != RestrictionStatus::ACTIVE || hold_transaction != resolution.unresolved_transactions.end())
                {
                    return UnresolvedOperationHoldReleaseValidationResult::INVARIANT_FAILURE;
                }

                return UnresolvedOperationHoldReleaseValidationResult::READY;
            }

            case UnresolvedOperationHoldReleaseState::RELEASE_PENDING:
            {
                if (hold_snapshot->status == RestrictionStatus::RELEASED)
                {
                    // The Registry has committed the release.
                    // The caller may now perform final confirmation/cleanup.
                    if (hold_transaction != resolution.unresolved_transactions.end())
                    {
                        return UnresolvedOperationHoldReleaseValidationResult::INVARIANT_FAILURE;
                    }

                    return UnresolvedOperationHoldReleaseValidationResult::READY;
                }

                if (hold_snapshot->status != RestrictionStatus::ACTIVE || hold_transaction == resolution.unresolved_transactions.end())
                {
                    return UnresolvedOperationHoldReleaseValidationResult::INVARIANT_FAILURE;
                }

                switch (hold_transaction->issue)
                {
                    case RestrictionEventTransactionIssue::PENDING:
                    case RestrictionEventTransactionIssue::OUTCOME_UNKNOWN:
                    case RestrictionEventTransactionIssue::EVENT_NOT_FOUND:
                        return UnresolvedOperationHoldReleaseValidationResult::DEFERRED;

                    case RestrictionEventTransactionIssue::SUBMISSION_FAILED:
                    case RestrictionEventTransactionIssue::INVALID_EVENT:
                    case RestrictionEventTransactionIssue::EVENT_ID_CONFLICT:
                    case RestrictionEventTransactionIssue::TERMINAL_FAILURE:
                    case RestrictionEventTransactionIssue::STATE_CONFLICT:
                    default:
                        return UnresolvedOperationHoldReleaseValidationResult::INVARIANT_FAILURE;
                }
            }

            default:
                return UnresolvedOperationHoldReleaseValidationResult::INVARIANT_FAILURE;
        }
    }
    catch (...)
    {
        // Any exception prevents reliable validation.
        return UnresolvedOperationHoldReleaseValidationResult::INVARIANT_FAILURE;
    }
}


void RuntimeController::advanceUnresolvedOperationHoldRelease(const RestrictionEventTransactionResolutionResult& resolution) noexcept
{
    // Any failure in the release protocol activates the independent
    // Runtime Coordination Hold. The unresolved-operation local hold
    // remains active.
    auto activateCoordinationFailure = [&](const char* reason) noexcept
    {
        try
        {
            (void)activateRuntimeCoordinationHold(reason);
        }
        catch (...)
        {
            // Preserve the local coordination safety latch even if
            // Registry registration of that hold fails.
            runtime_coordination_hold_active_ = true;
        }
    };

    // This is the only location where the local unresolved-operation
    // hold is cleared. It is called only after Registry confirmation.
    auto clearConfirmedHold = [&]() noexcept
    {
        unresolved_operation_hold_release_expected_version_.reset();

        unresolved_operation_hold_release_state_ = UnresolvedOperationHoldReleaseState::NOT_REQUESTED;

        unresolved_operation_restriction_id_.reset();

        // Clear the latch last.
        unresolved_operation_hold_active_ = false;
    };

    try
    {
        if (!unresolved_operation_hold_active_ || !unresolved_operation_restriction_id_.has_value())
        {
            activateCoordinationFailure("Unresolved-operation hold release was requested without a valid retained local hold.");

            return;
        }

        // Revalidate the complete release preconditions against the
        // authoritative Operation and Restriction Registry state.
        const UnresolvedOperationHoldReleaseValidationResult validation = validateUnresolvedOperationHoldRelease(resolution);

        switch (validation)
        {
            case UnresolvedOperationHoldReleaseValidationResult::DEFERRED:
            {
                // Another Operation remains unresolved, a cooldown
                // is not yet confirmed, or a Registry transaction
                // still requires resolution.
                return;
            }

            case UnresolvedOperationHoldReleaseValidationResult::INVARIANT_FAILURE:
            {
                activateCoordinationFailure("Unresolved-operation hold release preconditions failed invariant validation.");

                return;
            }

            case UnresolvedOperationHoldReleaseValidationResult::READY:
            {
                break;
            }

            default:
            {
                activateCoordinationFailure("Unresolved-operation hold release validation returned an unrecognized result.");

                return;
            }
        }

        const RestrictionId& hold_id = unresolved_operation_restriction_id_.value();

        // Path 1: Initiate the release exactly once.
        if (unresolved_operation_hold_release_state_ == UnresolvedOperationHoldReleaseState::NOT_REQUESTED)
        {
            if (unresolved_operation_hold_release_expected_version_.has_value())
            {
                activateCoordinationFailure("Unrequested unresolved-operation hold release unexpectedly retained an authorization version.");

                return;
            }

            const std::optional<RestrictionSnapshot> hold_snapshot = restriction_registry_.getRestriction(hold_id);

            if (!hold_snapshot.has_value() ||
                hold_snapshot->restriction_id != hold_id ||
                hold_snapshot->restriction_type != RestrictionType::UNRESOLVED_OPERATION ||
                hold_snapshot->status != RestrictionStatus::ACTIVE ||
                hold_snapshot->expires_at.has_value() ||
                hold_snapshot->version == 0)
            {
                activateCoordinationFailure("Unresolved-operation hold Registry record failed validation before release initiation.");

                return;
            }

            const std::uint64_t expected_version = hold_snapshot->version;

            // Retain the authorization version and pending state
            // before invoking the Registry.
            unresolved_operation_hold_release_expected_version_ =
                expected_version;

            unresolved_operation_hold_release_state_ = UnresolvedOperationHoldReleaseState::RELEASE_PENDING;

            const std::string release_reason =
                "All registered Operations have been checked; none remains UNRESOLVED, and all retained late-resolution cooldowns have been verified.";

            RestrictionReleaseAuthorization authorization(
                hold_id,
                RestrictionType::UNRESOLVED_OPERATION,
                expected_version,
                release_reason
            );

            const RestrictionReleaseResult release_result = restriction_registry_.releaseRestriction(authorization);

            switch (release_result)
            {
                case RestrictionReleaseResult::PENDING:
                {
                    // The Registry owns the original transaction.
                    // Verify that the record remains at its prior
                    // state and retain the authorization version.
                    const std::optional<RestrictionSnapshot> pending_snapshot = restriction_registry_.getRestriction(hold_id);

                    if (!pending_snapshot.has_value() ||
                        pending_snapshot->restriction_id != hold_id ||
                        pending_snapshot->restriction_type != RestrictionType::UNRESOLVED_OPERATION ||
                        pending_snapshot->status != RestrictionStatus::ACTIVE ||
                        pending_snapshot->expires_at.has_value() ||
                        pending_snapshot->version != expected_version)
                    {
                        activateCoordinationFailure("Pending unresolved-operation hold release did not preserve the expected Registry record state.");
                    }

                    // Do not submit another release request.
                    return;
                }

                case RestrictionReleaseResult::RELEASED:
                {
                    // The Registry reports immediate commitment.
                    // Independently verify the exact resulting record.
                    const std::optional<RestrictionSnapshot> released_snapshot = restriction_registry_.getRestriction(hold_id);

                    if (expected_version == std::numeric_limits<std::uint64_t>::max() ||
                        !released_snapshot.has_value() ||
                        released_snapshot->restriction_id != hold_id ||
                        released_snapshot->restriction_type != RestrictionType::UNRESOLVED_OPERATION ||
                        released_snapshot->status != RestrictionStatus::RELEASED ||
                        released_snapshot->expires_at.has_value() ||
                        released_snapshot->version != expected_version + 1)
                    {
                        activateCoordinationFailure("Registry reported unresolved-operation hold release without the expected committed version.");

                        return;
                    }

                    clearConfirmedHold();
                    return;
                }

                default:
                {
                    // The release was not confirmed. Preserve both
                    // the local hold and its retained release state.
                    activateCoordinationFailure("Restriction Registry did not confirm unresolved-operation hold release.");

                    return;
                }
            }
        }

        // Path 2: Confirm a previously pending release.
        if (unresolved_operation_hold_release_state_ == UnresolvedOperationHoldReleaseState::RELEASE_PENDING)
        {
            if (!unresolved_operation_hold_release_expected_version_.has_value())
            {
                activateCoordinationFailure("Pending unresolved-operation hold release has no retained authorization version");

                return;
            }

            const std::uint64_t expected_version = unresolved_operation_hold_release_expected_version_.value();

            if (expected_version == std::numeric_limits<std::uint64_t>::max())
            {
                activateCoordinationFailure("Pending unresolved-operation hold release retained an exhausted Registry version.");

                return;
            }

            // Validation returned READY for RELEASE_PENDING only
            // when the Registry reports RELEASED and no matching
            // transaction remains unresolved.
            const std::optional<RestrictionSnapshot> released_snapshot = restriction_registry_.getRestriction(hold_id);

            if (!released_snapshot.has_value() ||
                released_snapshot->restriction_id != hold_id ||
                released_snapshot->restriction_type != RestrictionType::UNRESOLVED_OPERATION ||
                released_snapshot->status != RestrictionStatus::RELEASED ||
                released_snapshot->expires_at.has_value() ||
                released_snapshot->version != expected_version + 1)
            {
                activateCoordinationFailure("Previously pending unresolved-operation hold release failed final Registry confirmation.");

                return;
            }

            clearConfirmedHold();
            return;
        }

        activateCoordinationFailure("Unresolved-operation hold release entered an unrecognized local state.");
    }
    catch (...)
    {
        // Preserve the local unresolved-operation hold and activate
        // the independent coordination safety latch.
        activateCoordinationFailure("An exception occurred while advancing unresolved-operation hold release.");
    }
}

void RuntimeController::activateUnresolvedOperationHold(const OperationId& operation_id, const AttemptId& attempt_id) noexcept
{
    // Activate the local safety latch before any operation
    // that might throw or fail.
    unresolved_operation_hold_active_ = true;

    try
    {
        bool new_restriction_id = false;

        // Generate the restriction ID only once.
        // Retain it if registration becomes pending or uncertain.
        if (!unresolved_operation_restriction_id_.has_value())
        {
            unresolved_operation_restriction_id_.emplace(identifier_provider_.nextRestrictionId());

            new_restriction_id = true;
        }

        // On subsequent activation attempts, resolve the existing
        // Registry transaction before attempting another registration.
        if (!new_restriction_id)
        {
            const RestrictionEventTransactionResolutionResult resolution = restriction_registry_.resolvePendingEventTransactions();

            for (const auto& unresolved : resolution.unresolved_transactions)
            {
                if (unresolved.restriction_id == unresolved_operation_restriction_id_.value())
                {
                    // The original transaction is still unresolved.
                    // Do not submit another registration.
                    return;
                }
            }

            // Check whether the original registration was committed.
            const std::optional<RestrictionSnapshot> existing = restriction_registry_.getRestriction(unresolved_operation_restriction_id_.value());

            if (existing.has_value())
            {
                if (existing->restriction_type != RestrictionType::UNRESOLVED_OPERATION ||
                    existing->status != RestrictionStatus::ACTIVE ||
                    existing->expires_at.has_value())
                {
                    // Keep the local hold active. The Registry record
                    // does not satisfy the expected restriction contract.
                    return;
                }

                return;
            }
        }

        const std::string reason = "Execution outcome is UNKNOWN for Operation " + operation_id.getValue() + ", Attempt " + attempt_id.getValue() +
            ". Reconciliation is required.";

        RestrictionActivationAuthorization authorization(
            unresolved_operation_restriction_id_.value(),
            RestrictionType::UNRESOLVED_OPERATION,
            std::nullopt,
            reason);

        (void)restriction_registry_.registerRestriction(authorization);
    }
    catch (...)
    {
        // The local safety latch remains active even if ID generation,
        // Registry resolution, or restriction registration fails.
    }
}

bool RuntimeController::ensureLateResolutionCooldown(const OperationId& operation_id)
{
    const std::string operation_key = operation_id.getValue();

    try
    {
        auto cooldown_iterator = late_resolution_cooldowns_.find(operation_key);

        // Create the identity and deadline exactly once.
        if (cooldown_iterator == late_resolution_cooldowns_.end())
        {
            const TimePoint expires_at = clock_.now() + std::chrono::seconds{30};

            RestrictionId restriction_id = identifier_provider_.nextRestrictionId();

            LateResolutionCooldownRecord record{
                std::move(restriction_id),
                expires_at,
                LateResolutionCooldownState::REGISTRATION_REQUIRED
            };

            cooldown_iterator = late_resolution_cooldowns_.emplace(
                operation_key,
                std::move(record)).first;
        }

        LateResolutionCooldownRecord& cooldown = cooldown_iterator->second;

        // Maintain the maximum local deadline. This is independent
        // of whether the Registry has committed its restriction yet.
        if (!late_resolution_cooldown_until_.has_value() || cooldown.expires_at > late_resolution_cooldown_until_.value())
        {
            late_resolution_cooldown_until_ = cooldown.expires_at;
        }

        if (cooldown.state == LateResolutionCooldownState::REGISTRATION_FAILED)
        {
            return false;
        }

        // First check for an already committed Registry record.
       std::optional<RestrictionSnapshot> existing = restriction_registry_.getRestriction(cooldown.restriction_id);

        if (existing.has_value())
        {
            const bool metadata_matches = existing->restriction_id == cooldown.restriction_id &&
                existing->restriction_type == RestrictionType::COOLDOWN &&
                existing->expires_at.has_value() &&
                existing->expires_at.value() == cooldown.expires_at;

            const bool committed_status = existing->status == RestrictionStatus::ACTIVE || existing->status == RestrictionStatus::EXPIRED;

            if (!metadata_matches || !committed_status)
            {
                cooldown.state = LateResolutionCooldownState::REGISTRATION_FAILED;

                (void)activateRuntimeCoordinationHold("Late-resolution cooldown Registry record does not match its retained identity or metadata.");

                return false;
            }

            cooldown.state = LateResolutionCooldownState::REGISTERED;
            return true;
        }

        // Resolve the original transaction before considering a retry.
        const RestrictionEventTransactionResolutionResult resolution = restriction_registry_.resolvePendingEventTransactions();

        for (const auto& unresolved : resolution.unresolved_transactions)
        {
            if (unresolved.restriction_id != cooldown.restriction_id)
            {
                continue;
            }

            switch (unresolved.issue)
            {
                case RestrictionEventTransactionIssue::PENDING:
                case RestrictionEventTransactionIssue::OUTCOME_UNKNOWN:
                case RestrictionEventTransactionIssue::EVENT_NOT_FOUND:
                {
                    cooldown.state = LateResolutionCooldownState::REGISTRATION_PENDING;

                    return true;
                }

                case RestrictionEventTransactionIssue::TERMINAL_FAILURE:
                case RestrictionEventTransactionIssue::STATE_CONFLICT:
                case RestrictionEventTransactionIssue::SUBMISSION_FAILED:
                case RestrictionEventTransactionIssue::INVALID_EVENT:
                case RestrictionEventTransactionIssue::EVENT_ID_CONFLICT:
                {
                    cooldown.state = LateResolutionCooldownState::REGISTRATION_FAILED;

                    (void)activateRuntimeCoordinationHold("Late-resolution cooldown Registry transaction entered a terminal failure state.");

                    return false;
                }
            }
        }

        // Resolution may have committed the record.
         existing.reset();

         const auto refreshed_restriction = restriction_registry_.getRestriction(cooldown.restriction_id);

         if (refreshed_restriction.has_value())
         {
             existing.emplace(std::move(refreshed_restriction.value()));
         }

        if (existing.has_value())
        {
            const bool metadata_matches = existing->restriction_id == cooldown.restriction_id &&
                existing->restriction_type == RestrictionType::COOLDOWN &&
                existing->expires_at.has_value() &&
                existing->expires_at.value() == cooldown.expires_at;

            const bool committed_status = existing->status == RestrictionStatus::ACTIVE || existing->status == RestrictionStatus::EXPIRED;

            if (!metadata_matches || !committed_status)
            {
                cooldown.state = LateResolutionCooldownState::REGISTRATION_FAILED;

                (void)activateRuntimeCoordinationHold("Late-resolution cooldown Registry record failed post-resolution validation.");

                return false;
            }

            cooldown.state = LateResolutionCooldownState::REGISTERED;
            return true;
        }

        // The original transaction is no longer pending and no
        // record was committed. Retry only while the original
        // deadline remains in the future, using the same ID.
        if (clock_.now() >= cooldown.expires_at)
        {
            cooldown.state = LateResolutionCooldownState::REGISTRATION_FAILED;

            (void)activateRuntimeCoordinationHold("Late-resolution cooldown registration was not confirmed before its original deadline.");

            return false;
        }

        RestrictionActivationAuthorization authorization(
            cooldown.restriction_id,
            RestrictionType::COOLDOWN,
            cooldown.expires_at,
            "Thirty-second cooldown following terminal late resolution of Operation " +
                operation_key + "."
        );

        const RestrictionRegistrationResult registration_result = restriction_registry_.registerRestriction(authorization);

        switch (registration_result)
        {
            case RestrictionRegistrationResult::REGISTERED:
            {
                existing.reset();

                const auto refreshed_restriction = restriction_registry_.getRestriction(cooldown.restriction_id);

                if (refreshed_restriction.has_value())
                {
                   existing.emplace(std::move(refreshed_restriction.value()));
                }

                if (!existing.has_value() ||
                    existing->restriction_type != RestrictionType::COOLDOWN ||
                    existing->status != RestrictionStatus::ACTIVE ||
                    !existing->expires_at.has_value() ||
                    existing->expires_at.value() != cooldown.expires_at)
                {
                    cooldown.state = LateResolutionCooldownState::REGISTRATION_FAILED;

                    (void)activateRuntimeCoordinationHold("Late-resolution cooldown registration returned REGISTERED but its Registry record could not be verified.");

                    return false;
                }

                cooldown.state = LateResolutionCooldownState::REGISTERED;

                return true;
            }

            case RestrictionRegistrationResult::PENDING:
            {
                cooldown.state = LateResolutionCooldownState::REGISTRATION_PENDING;

                return true;
            }

            default:
            {
                cooldown.state = LateResolutionCooldownState::REGISTRATION_FAILED;

                (void)activateRuntimeCoordinationHold("Late-resolution cooldown registration failed definitively.");

                return false;
            }
        }
    }
    catch (...)
    {
        // Preserve the local deadline and retained ID if they were
        // already created. Never generate a replacement ID here.
        runtime_coordination_hold_active_ = true;

        try
        {
            (void)activateRuntimeCoordinationHold("Exception while establishing a late-resolution cooldown.");
        }
        catch (...)
        {
            runtime_coordination_hold_active_ = true;
        }

        return false;
    }
}

bool RuntimeController::advanceLateResolutionCooldowns(const RestrictionEventTransactionResolutionResult& resolution)
{
    try
    {
        for (auto& entry : late_resolution_cooldowns_)
        {
            const std::string& operation_key = entry.first;
            LateResolutionCooldownRecord& cooldown = entry.second;

            const std::optional<RestrictionSnapshot> existing = restriction_registry_.getRestriction(cooldown.restriction_id);

            if (existing.has_value())
            {
                const bool metadata_matches =
                    existing->restriction_id == cooldown.restriction_id &&
                    existing->restriction_type == RestrictionType::COOLDOWN &&
                    existing->expires_at.has_value() &&
                    existing->expires_at.value() == cooldown.expires_at;

                const bool committed_status = existing->status == RestrictionStatus::ACTIVE || existing->status == RestrictionStatus::EXPIRED;

                if (!metadata_matches || !committed_status)
                {
                    cooldown.state = LateResolutionCooldownState::REGISTRATION_FAILED;

                    (void)activateRuntimeCoordinationHold("Late-resolution cooldown Registry record failed validation during transaction refresh.");

                    return false;
                }

                cooldown.state = LateResolutionCooldownState::REGISTERED;

                continue;
            }

            const auto unresolved_iterator = std::find_if(
                    resolution.unresolved_transactions.begin(),
                    resolution.unresolved_transactions.end(),
                    [&](const RestrictionEventTransactionResolution& transaction)
                    {
                        return transaction.restriction_id == cooldown.restriction_id;
                    }
                );

            if (unresolved_iterator != resolution.unresolved_transactions.end())
            {
                switch (unresolved_iterator->issue)
                {
                    case RestrictionEventTransactionIssue::PENDING:
                    case RestrictionEventTransactionIssue::OUTCOME_UNKNOWN:
                    case RestrictionEventTransactionIssue::EVENT_NOT_FOUND:
                    {
                        cooldown.state = LateResolutionCooldownState::REGISTRATION_PENDING;

                        continue;
                    }

                    case RestrictionEventTransactionIssue::TERMINAL_FAILURE:
                    case RestrictionEventTransactionIssue::STATE_CONFLICT:
                    case RestrictionEventTransactionIssue::SUBMISSION_FAILED:
                    case RestrictionEventTransactionIssue::INVALID_EVENT:
                    case RestrictionEventTransactionIssue::EVENT_ID_CONFLICT:
                    {
                        cooldown.state = LateResolutionCooldownState::REGISTRATION_FAILED;

                        (void)activateRuntimeCoordinationHold("Late-resolution cooldown transaction has a terminal Registry issue.");

                        return false;
                    }
                }
            }

            // No committed record and no unresolved transaction:
            // retry using the retained ID and original deadline.
            if (!ensureLateResolutionCooldown(OperationId{operation_key}))
            {
                return false;
            }
        }

        return true;
    }
    catch (...)
    {
        runtime_coordination_hold_active_ = true;

        try
        {
            (void)activateRuntimeCoordinationHold("Exception while refreshing late-resolution cooldown registrations.");
        }
        catch (...)
        {
            runtime_coordination_hold_active_ = true;
        }

        return false;
    }
}

ActionProcessingResult RuntimeController::processAction(const ActionIntent& intent)
{
    ActionProcessingResult result{};

     auto activateCoordinationHold = [&](const char* reason) noexcept
    {
        try
        {
            (void)activateRuntimeCoordinationHold(reason);
        }
        catch (...)
        {
            // activateRuntimeCoordinationHold() sets the local
            // safety latch before performing Registry operations.
            // Preserve that local hold even if activation throws.
            runtime_coordination_hold_active_ = true;
        }
    };

    // Stage 1: Common ActionIntent envelope checks.
    if (!intent.actionPayload())
    {
        result.status = ActionProcessingStatus::REQUEST_REJECTED;

        result.reason_codes.push_back("REQUEST_ACTION_PAYLOAD_MISSING");

        return result;
    }

    if (!intent.expectedOutcome())
    {
        result.status = ActionProcessingStatus::REQUEST_REJECTED;

        result.reason_codes.push_back("REQUEST_EXPECTED_OUTCOME_MISSING");

        return result;
    }

    // Stage 2: Environment-specific request validation.
    environment::RequestValidationResult validation_result{};

    try
    {
        validation_result = environment_integration_->validator().validateRequest(intent);
    }
    catch (...)
    {
        result.status = ActionProcessingStatus::VALIDATION_ERROR;

        result.reason_codes.push_back("REQUEST_VALIDATION_EXCEPTION");

        return result;
    }

    result.reason_codes = validation_result.reason_codes;

    switch (validation_result.status)
    {
        case environment::RequestValidationStatus::REJECTED:
        {
            result.status = ActionProcessingStatus::REQUEST_REJECTED;

            return result;
        }

        case environment::RequestValidationStatus::ERROR:
        {
            result.status = ActionProcessingStatus::VALIDATION_ERROR;

            return result;
        }

        case environment::RequestValidationStatus::VALID:
        {
            break;
        }

        default:
        {
            result.status = ActionProcessingStatus::VALIDATION_ERROR;

            result.reason_codes.push_back("REQUEST_VALIDATION_STATUS_INVALID");

            return result;
        }
    }

    // A VALID result must contain all representations
    // required by later Runtime stages.
    if (!validation_result.validated_action ||
        !validation_result.validated_expected_outcome ||
        !validation_result.policy_context.has_value())
    {
        result.status = ActionProcessingStatus::VALIDATION_ERROR;

        result.reason_codes.push_back("VALIDATION_RESULT_INCOMPLETE");

        return result;
    }

    // Stage 3: Restriction assessment.
    RestrictionAssessmentResult restriction_result{};

    try
    {
        restriction_result = restriction_registry_.assessRestrictions();
    }
    catch (...)
    {
        result.status = ActionProcessingStatus::RESTRICTION_ASSESSMENT_ERROR;

        result.reason_codes.push_back("RESTRICTION_ASSESSMENT_EXCEPTION");

        return result;
    }

    if (runtime_coordination_hold_active_)
    {
        result.status = ActionProcessingStatus::ADMISSION_HOLD;

        result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

        return result;
    }

    // Unresolved expiration issues prevent the assessment
    // from being treated as successfully completed.
    if (!restriction_result.expiration_issues.empty())
    {
        result.status = ActionProcessingStatus::RESTRICTION_ASSESSMENT_ERROR;

        for (const auto& issue : restriction_result.expiration_issues)
        {
             switch (issue.issue)
             {
                case RestrictionEventTransactionIssue::SUBMISSION_FAILED:
                {
                     result.reason_codes.push_back("RESTRICTION_EXPIRATION_SUBMISSION_FAILED");
                     break;
                }

                case RestrictionEventTransactionIssue::INVALID_EVENT:
                {
                     result.reason_codes.push_back("RESTRICTION_EXPIRATION_EVENT_INVALID");
                     break;
                }

                case RestrictionEventTransactionIssue::EVENT_ID_CONFLICT:
                {
                     result.reason_codes.push_back("RESTRICTION_EXPIRATION_EVENT_ID_CONFLICT");
                     break;
                }

                case RestrictionEventTransactionIssue::PENDING:
                {
                     result.reason_codes.push_back("RESTRICTION_EXPIRATION_PENDING_STATE_INCONSISTENT");
                     break;
                }

                case RestrictionEventTransactionIssue::OUTCOME_UNKNOWN:
                {
                     result.reason_codes.push_back("RESTRICTION_EXPIRATION_OUTCOME_UNKNOWN");
                     break;
                }

                case RestrictionEventTransactionIssue::EVENT_NOT_FOUND:
                {
                     result.reason_codes.push_back("RESTRICTION_EXPIRATION_EVENT_NOT_FOUND");
                     break;
                }

                case RestrictionEventTransactionIssue::TERMINAL_FAILURE:
                {
                     result.reason_codes.push_back("RESTRICTION_EXPIRATION_TERMINAL_FAILURE");
                     break;
                }

                case RestrictionEventTransactionIssue::STATE_CONFLICT:
                {
                     result.reason_codes.push_back("RESTRICTION_EXPIRATION_STATE_CONFLICT");
                     break;
                }

                default:
                {
                     result.reason_codes.push_back("RESTRICTION_EXPIRATION_ISSUE_INVALID");
                     break;
                }
             }
        }

        return result;
     }

     // An uncommitted registration may become an execution-blocking
     // restriction. Admission must not proceed while its status is unresolved.
     if (!restriction_result.pending_registrations.empty())
     {
        result.status = ActionProcessingStatus::RESTRICTION_ASSESSMENT_ERROR;

        result.reason_codes.push_back("RESTRICTION_REGISTRATION_UNRESOLVED");

        return result;
     }

    // Executor health is a Runtime-owned admission condition.
    // The local block applies before Registry restriction activation
    // and remains active while registration or release is unresolved.
    if (executor_health_dispatch_blocked_ || executor_health_restriction_state_ != ExecutorHealthRestrictionState::INACTIVE)
    {
        result.status = ActionProcessingStatus::ADMISSION_HOLD;

        result.reason_codes.push_back("EXECUTOR_HEALTH_DISPATCH_BLOCKED");

        if (executor_health_cooldown_until_.has_value())
        {
            const TimePoint current_time = clock_.now();

            const TimePoint& deadline = executor_health_cooldown_until_.value();

            if (current_time >= deadline)
            {
                // Reassessment is due. This does not authorize admission.
                result.cooldown_remaining_seconds = 0U;
            }
            else
            {
              // Round upward so the Agent is never told to retry
              // earlier than the actual reassessment deadline.
              const auto remaining_seconds = std::chrono::ceil<std::chrono::seconds>(deadline - current_time).count();

              const std::uint64_t bounded_seconds = std::min<std::uint64_t>(static_cast<std::uint64_t>(remaining_seconds), std::numeric_limits<std::uint32_t>::max());

              result.cooldown_remaining_seconds =  static_cast<std::uint32_t>(bounded_seconds);
            }
        }

        return result;
    }

    if (late_resolution_cooldown_until_.has_value())
    {
       const TimePoint current_time = clock_.now();

       const TimePoint& deadline = late_resolution_cooldown_until_.value();

       if (current_time < deadline)
       {
           result.status = ActionProcessingStatus::ADMISSION_HOLD;

           result.reason_codes.push_back("LATE_RESOLUTION_COOLDOWN_ACTIVE");

           const auto remaining_seconds =
               std::chrono::ceil<std::chrono::seconds>(
                   deadline - current_time).count();

           const std::uint64_t bounded_seconds =
               std::min<std::uint64_t>(
                   static_cast<std::uint64_t>(remaining_seconds),
                   std::numeric_limits<std::uint32_t>::max());

            result.cooldown_remaining_seconds = static_cast<std::uint32_t>(bounded_seconds);

            return result;
       }
    }

    if (unresolved_operation_hold_active_)
    {
       result.status = ActionProcessingStatus::ADMISSION_HOLD;

       result.reason_codes.push_back("UNRESOLVED_OPERATION_HOLD_ACTIVE");

       return result;
    }

    // Enforce both the aggregate eligibility result and
    // the per-restriction blocking information.
    bool blocking_restriction_found = false;

    for (const auto& restriction : restriction_result.assessment.active_restrictions)
    {
        if (!restriction.blocks_execution)
        {
            continue;
        }

        blocking_restriction_found = true;

        if (!restriction.blocking_reason.empty())
        {
            result.reason_codes.push_back(restriction.blocking_reason);
        }
        else
        {
            result.reason_codes.push_back("ACTIVE_RESTRICTION_BLOCKS_EXECUTION");
        }
    }

    if (!restriction_result.assessment.eligible || blocking_restriction_found)
    {
        result.status = ActionProcessingStatus::RESTRICTION_BLOCKED;

        if (!blocking_restriction_found)
        {
            result.reason_codes.push_back("RESTRICTION_ASSESSMENT_NOT_ELIGIBLE");
        }

        return result;
    }

    // Stage 4: Admission Control.
    AggregateAdmissionResult admission_result{};

    try
    {
        admission_result = admission_controller_.evaluate(intent, *validation_result.policy_context);
    }
    catch (...)
    {
        result.status = ActionProcessingStatus::ADMISSION_ERROR;

        result.reason_codes.push_back("ADMISSION_EVALUATION_EXCEPTION");

        return result;
    }

    // Preserve aggregate-level reason codes.
    result.reason_codes.insert(result.reason_codes.end(), admission_result.reason_codes.begin(), admission_result.reason_codes.end());

    // Preserve policy-level reason codes as well.
    for (const auto& policy_result : admission_result.policy_results)
    {
        result.reason_codes.insert(result.reason_codes.end(), policy_result.reason_codes.begin(), policy_result.reason_codes.end());
    }

    // Runtime independently validates the aggregate result.
    // ERROR or an invalid evaluation status is not a decision.
    if (admission_result.evaluation_status != AdmissionEvaluationStatus::COMPLETED)
    {
        result.status = ActionProcessingStatus::ADMISSION_ERROR;

        result.reason_codes.push_back( "ADMISSION_EVALUATION_NOT_COMPLETED");

        return result;
    }

    if (!admission_result.decision.has_value())
    {
        result.status = ActionProcessingStatus::ADMISSION_ERROR;

        result.reason_codes.push_back( "ADMISSION_DECISION_MISSING");

        return result;
    }

    if (admission_result.policy_results.empty())
    {
        result.status = ActionProcessingStatus::ADMISSION_ERROR;

        result.reason_codes.push_back("ADMISSION_POLICY_RESULTS_EMPTY");

        return result;
    }

    // Derive the expected aggregate decision from the
    // individual policy outcomes and compare it with the
    // decision supplied by the aggregator.
    bool has_reject = false;
    bool has_hold = false;
    bool has_error = false;

    for (const auto& policy_result : admission_result.policy_results)
    {
        switch (policy_result.outcome)
        {
            case PolicyOutcome::PASS:
            {
                break;
            }

            case PolicyOutcome::REJECT:
            {
                has_reject = true;
                break;
            }

            case PolicyOutcome::HOLD:
            {
                has_hold = true;
                break;
            }

            case PolicyOutcome::ERROR:
            {
                has_error = true;
                break;
            }

            default:
            {
                has_error = true;
                break;
            }
        }
    }

    // A policy evaluation error prevents a reliable
    // admission decision, even if another policy rejected.
    if (has_error)
    {
        result.status = ActionProcessingStatus::ADMISSION_ERROR;

        result.reason_codes.push_back( "ADMISSION_POLICY_RESULT_ERROR");

        return result;
    }

    AdmissionDecision expected_decision{};

    if (has_reject)
    {
        expected_decision = AdmissionDecision::REJECT;
    }
    else if (has_hold)
    {
        expected_decision = AdmissionDecision::HOLD;
    }
    else
    {
        expected_decision = AdmissionDecision::ACCEPT;
    }

    if (*admission_result.decision != expected_decision)
    {
        result.status = ActionProcessingStatus::ADMISSION_ERROR;

        result.reason_codes.push_back("ADMISSION_DECISION_INCONSISTENT");

        return result;
    }

    // Enforce the admission decision.
    switch (*admission_result.decision)
    {
        case AdmissionDecision::REJECT:
        {
            result.status = ActionProcessingStatus::ADMISSION_REJECTED;

            return result;
        }

        case AdmissionDecision::HOLD:
        {
            result.status = ActionProcessingStatus::ADMISSION_HOLD;

            return result;
        }

        case AdmissionDecision::ACCEPT:
        {
            break;
        }

        default:
        {
            result.status = ActionProcessingStatus::ADMISSION_ERROR;

            result.reason_codes.push_back("ADMISSION_DECISION_INVALID");

            return result;
        }
    }

    // Stage 5: Mutable environment precondition checking.
    environment::PreconditionsCheckResult precondition_result{};

    try
    {
        precondition_result = environment_integration_->validator().checkPreconditions(*validation_result.validated_action);
    }
    catch (...)
    {
        result.status = ActionProcessingStatus::PRECONDITION_ERROR;

        result.reason_codes.push_back("PRECONDITION_CHECK_EXCEPTION");

        return result;
    }

    result.reason_codes.insert(result.reason_codes.end(), precondition_result.reason_codes.begin(), precondition_result.reason_codes.end());

    switch (precondition_result.status)
    {
        case environment::PreconditionsStatus::PASS:
        {
            break;
        }

        case environment::PreconditionsStatus::FAIL:
        {
            result.status = ActionProcessingStatus::PRECONDITION_FAILED;

            return result;
        }

        case environment::PreconditionsStatus::ERROR:
        {
            result.status = ActionProcessingStatus::PRECONDITION_ERROR;

            return result;
        }

        default:
        {
            result.status = ActionProcessingStatus::PRECONDITION_ERROR;

            result.reason_codes.push_back("PRECONDITION_STATUS_INVALID");

            return result;
        }
    }

    // Stage 6: Runtime assigns the OperationId.
    std::optional<OperationId> operation_id{};

    try
    {
        operation_id.emplace(identifier_provider_.nextOperationId());
    }
    catch (...)
    {
        result.status = ActionProcessingStatus::OPERATION_CREATION_ERROR;

        result.reason_codes.push_back("OPERATION_ID_GENERATION_EXCEPTION");

        return result;
    }

    // Stage 7: OperationFactory constructs the Operation.
    std::unique_ptr<Operation> operation{};

    try
    {
        operation = OperationFactory::create(*operation_id, intent, validation_result.validated_action, validation_result.validated_expected_outcome);
    }
    catch (...)
    {
        result.status = ActionProcessingStatus::OPERATION_CREATION_ERROR;

        result.reason_codes.push_back("OPERATION_FACTORY_EXCEPTION");

        return result;
    }

    // A successful factory call must produce an Operation.
    if (!operation)
    {
        result.status = ActionProcessingStatus::OPERATION_CREATION_ERROR;

        result.reason_codes.push_back("OPERATION_FACTORY_RETURNED_NULL");

        return result;
    }

    // Prepare the result's OperationId before registration.
    // This avoids copying the ID after Registry ownership
    // has already transferred.
    try
    {
        result.operation_id.emplace(*operation_id);
    }
    catch (...)
    {
        result.status = ActionProcessingStatus::OPERATION_CREATION_ERROR;

        result.reason_codes.push_back("OPERATION_ID_RESULT_COPY_EXCEPTION");

        return result;
    }

    // Stage 8: OperationRegistry registration.
    OperationRegistrationResult registration_result{};

    try
    {
        registration_result = operation_registry_.registerOperation(operation);
    }
    catch (...)
    {
        result.operation_id.reset();

        result.status = ActionProcessingStatus::OPERATION_REGISTRATION_ERROR;

        result.reason_codes.push_back("OPERATION_REGISTRATION_EXCEPTION");

        return result;
    }

    switch (registration_result)
    {
        case OperationRegistrationResult::REGISTERED:
        {

            // Capture the logical Operation's processing start time
            // immediately after successful Registry registration.
            //
            // This timestamp remains the reference point for execution,
            // verification, recovery, and reconciliation.
            try
            {
                const TimePoint processing_started_at = clock_.now();

                const auto [record_iterator, record_inserted] = operation_processing_records_.emplace(operation_id->getValue(),
                      OperationProcessingRecord{processing_started_at});

               (void)record_iterator;

               if (!record_inserted)
               {
                  result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                  result.reason_codes.push_back("OPERATION_PROCESSING_RECORD_ALREADY_EXISTS");

                  activateCoordinationHold("A processing record already exists for a newly registered Operation.");

                  result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                  return result;
               }
             }
             catch (...)
             {
                   result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                   result.reason_codes.push_back("OPERATION_PROCESSING_RECORD_CREATION_FAILED");

                   activateCoordinationHold("Runtime could not establish processing-time tracking for a registered Operation.");

                   result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                   return result;
             }

            // Successful registration must transfer ownership
            // to OperationRegistry.
            if (operation)
            {
                result.operation_id.reset();

                result.status = ActionProcessingStatus::OPERATION_REGISTRATION_ERROR;

                result.reason_codes.push_back("OPERATION_REGISTRATION_OWNERSHIP_INCONSISTENT");

                activateCoordinationHold("OperationRegistry reported successful registration without transferring Operation ownership.");

                result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                return result;
            }

            // Retrieve the Operation after ownership transfer.
            Operation* registered_operation = nullptr;

            try
            {
                registered_operation = operation_registry_.findOperation(*operation_id);
            }
            catch (...)
            {
                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back("REGISTERED_OPERATION_LOOKUP_EXCEPTION");

                 activateCoordinationHold("Registered Operation lookup failed after ownership transfer.");

                result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                return result;
           }

           if (registered_operation == nullptr)
           {
               result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

               result.reason_codes.push_back("REGISTERED_OPERATION_NOT_FOUND");

               activateCoordinationHold("Registered Operation could not be found after ownership transfer.");

               result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

               return result;
           }

            auto failRegisteredOperationCoordination = [&](LifecycleState expected_state, std::size_t expected_attempt_count, const char* reason_code) -> bool
            {
                 try
                 {
                    // Confirm the registered Operation identity.
                    if (registered_operation->getOperationId() != *operation_id)
                    {

                       activateCoordinationHold("Registered Operation identity does not match its assigned OperationId.");

                       result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                       return false;
                    }

                    // Confirm the exact lifecycle state.
                    if (registered_operation->getLifecycleState() != expected_state)
                    {

                       activateCoordinationHold("Runtime could not confirm the required Operation failure disposition.");

                       result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                       return false;
                    }

                    // Confirm the exact attempt history.
                    if (registered_operation->getAttemptCount() != expected_attempt_count)
                    {

                       activateCoordinationHold("Runtime could not confirm the required Operation failure disposition.");

                       result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                       return false;
                    }

                    LifecycleAuthorization failure_authorization{*operation_id, expected_state, LifecycleState::FAILED,
                       OperationFailureKind::PRE_EXECUTION_COORDINATION_FAILURE, std::string(reason_code)};

                    const LifecycleTransitionResult failure_result = registered_operation->tryTransitionLifecycleState(failure_authorization);

                    if (failure_result != LifecycleTransitionResult::TRANSITIONED)
                    {

                        activateCoordinationHold("Runtime could not confirm the required Operation failure disposition.");

                        result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                        return false;
                    }

                    // Verify the resulting terminal state and stored failure context.
                    const bool disposition_confirmed = registered_operation->getLifecycleState() == LifecycleState::FAILED &&
                    registered_operation->getFailureKind().has_value() &&
                    *registered_operation->getFailureKind() == OperationFailureKind::PRE_EXECUTION_COORDINATION_FAILURE &&
                    registered_operation->getFailureDetail().has_value() &&
                    *registered_operation->getFailureDetail() == reason_code;

                    if (!disposition_confirmed)
                    {
                        activateCoordinationHold("Registered Operation failure disposition could not be confirmed.");

                        result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                        return false;
                    }

                    return true;
                  }
                  catch (...)
                  {

                   activateCoordinationHold("Runtime could not confirm the required Operation failure disposition.");

                   result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                   return false;
                  }
             };

             // Verify that Registry lookup returned the expected Operation.
             try
             {
                if (registered_operation->getOperationId() != *operation_id)
                {
                   result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                   result.reason_codes.push_back("REGISTERED_OPERATION_ID_MISMATCH");

                   activateCoordinationHold("Registered Operation identity does not match its assigned OperationId.");

                   result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                   return result;
                }
             }
             catch (...)
             {
                   result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                   result.reason_codes.push_back("REGISTERED_OPERATION_ID_CHECK_EXCEPTION");

                   const bool operation_failed = failRegisteredOperationCoordination(LifecycleState::IDLE, 0, "REGISTERED_OPERATION_ID_CHECK_EXCEPTION");

                   result.reason_codes.push_back(operation_failed ? "REGISTERED_OPERATION_TERMINALIZED" : "REGISTERED_OPERATION_TERMINALIZATION_FAILED");

                    return result;
             }

             // The first attempt ID is retained for final consistency checks.
             std::optional<AttemptId> generated_attempt_id{};

            // Final consistency validation may terminally fail an Operation
            // only when its exact initial state and attempt history are confirmed.
           auto failFinalConsistencyValidation = [&](const char* reason_code) -> ActionProcessingResult
          {
              result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;
              result.reason_codes.push_back(reason_code);

              auto holdAndReturnResult = [&](const char* detail) -> ActionProcessingResult
              {
                  activateCoordinationHold(detail);

                  result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                  return result;
              };

          try
         {
            // Confirm the registered Operation identity.
            if (registered_operation->getOperationId() != *operation_id)
            {
               result.reason_codes.push_back("FINAL_VALIDATION_OPERATION_IDENTITY_UNCONFIRMED");

               return holdAndReturnResult("Final validation could not confirm the registered Operation identity.");
            }

           // Confirm the exact lifecycle state.
           if (registered_operation->getLifecycleState() != LifecycleState::VALIDATING)
           {
               result.reason_codes.push_back("FINAL_VALIDATION_FAILURE_DISPOSITION_NOT_APPLICABLE");

               return holdAndReturnResult("Final validation could not confirm the expected VALIDATING state.");
           }

           // Confirm exactly one attempt exists.
           if (registered_operation->getAttemptCount() != 1)
           {
               result.reason_codes.push_back("FINAL_VALIDATION_ATTEMPT_COUNT_UNCONFIRMED");

               return holdAndReturnResult("Final validation could not confirm the initial attempt count.");
           }

        // Independently inspect the generated initial attempt.
        if (!generated_attempt_id.has_value())
        {
            result.reason_codes.push_back("FINAL_VALIDATION_INITIAL_ATTEMPT_ID_UNAVAILABLE");

            return holdAndReturnResult("Final validation could not retrieve the generated initial AttemptId.");
        }

        const auto attempt_lookup = registered_operation->findAttempt(*generated_attempt_id);

        if (!attempt_lookup.has_value())
        {
            result.reason_codes.push_back("FINAL_VALIDATION_INITIAL_ATTEMPT_NOT_FOUND");

            return holdAndReturnResult("Final validation could not find the registered initial attempt.");
        }

        const ExecutionAttemptSnapshot& initial_attempt = *attempt_lookup;

        if (initial_attempt.attempt_id != *generated_attempt_id ||
            initial_attempt.operation_id != *operation_id ||
            initial_attempt.attempt_number != 1 ||
            initial_attempt.status != ExecutionStatus::NOT_STARTED)
        {
            result.reason_codes.push_back(
                "FINAL_VALIDATION_INITIAL_ATTEMPT_HISTORY_UNCONFIRMED");

            return holdAndReturnResult(
                "Final validation could not confirm the initial attempt history.");
        }

        // The exact initial state is confirmed. Runtime Controller
        // may now authorize the final consistency failure.
        LifecycleAuthorization failure_authorization{
            *operation_id,
            LifecycleState::VALIDATING,
            LifecycleState::FAILED,
            OperationFailureKind::FINAL_CONSISTENCY_VALIDATION_FAILURE,
            std::string(reason_code)
        };

        const LifecycleTransitionResult failure_result = registered_operation->tryTransitionLifecycleState(failure_authorization);

        if (failure_result != LifecycleTransitionResult::TRANSITIONED)
        {
            result.reason_codes.push_back("FINAL_VALIDATION_FAILURE_DISPOSITION_FAILED");

            return holdAndReturnResult("Final consistency failure transition could not be confirmed.");
        }

        // Confirm the resulting terminal state and stored failure context.
        const auto& stored_failure_kind = registered_operation->getFailureKind();

        const auto& stored_failure_detail = registered_operation->getFailureDetail();

        const bool disposition_confirmed = registered_operation->getLifecycleState() == LifecycleState::FAILED &&
            stored_failure_kind.has_value() &&
            *stored_failure_kind == OperationFailureKind::FINAL_CONSISTENCY_VALIDATION_FAILURE &&
            stored_failure_detail.has_value() &&
            *stored_failure_detail == reason_code;

        if (!disposition_confirmed)
        {
            result.reason_codes.push_back("FINAL_VALIDATION_FAILURE_DISPOSITION_NOT_CONFIRMED");

            return holdAndReturnResult("Final consistency failure disposition could not be confirmed.");
        }

        // The terminal failure disposition is confirmed.
        // No Runtime Coordination Hold is required.
        return result;
    }
    catch (...)
    {
        result.reason_codes.push_back("FINAL_VALIDATION_FAILURE_DISPOSITION_EXCEPTION");

        return holdAndReturnResult("An exception prevented confirmation of the final consistency failure disposition.");
    }
};
    auto failPreReadyCoordination = [&](const char* reason_code) -> bool
    {
    auto failClosed = [&](const char* detail) -> bool
    {
        activateCoordinationHold(detail);

        result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

        return false;
    };

    try
    {
        // Confirm the registered Operation identity.
        if (registered_operation == nullptr || registered_operation->getOperationId() != *operation_id)
        {
            return failClosed("Pre-READY failure disposition could not confirm the registered Operation identity.");
        }

        // Confirm the exact lifecycle state.
        if (registered_operation->getLifecycleState() != LifecycleState::VALIDATING)
        {
            return failClosed("Pre-READY failure disposition could not confirm the VALIDATING state.");
        }

        // Confirm exactly one attempt exists.
        if (registered_operation->getAttemptCount() != 1)
        {
            return failClosed("Pre-READY failure disposition could not confirm the initial attempt count.");
        }

        // Confirm the generated initial AttemptId is available.
        if (!generated_attempt_id.has_value())
        {
            return failClosed("Pre-READY failure disposition could not retrieve the generated AttemptId.");
        }

        // Independently inspect the initial attempt.
        const auto attempt_lookup = registered_operation->findAttempt(*generated_attempt_id);

        if (!attempt_lookup.has_value())
        {
            return failClosed("Pre-READY failure disposition could not find the initial attempt.");
        }

        const ExecutionAttemptSnapshot& initial_attempt = *attempt_lookup;

        if (initial_attempt.attempt_id != *generated_attempt_id ||
            initial_attempt.operation_id != *operation_id ||
            initial_attempt.attempt_number != 1 ||
            initial_attempt.status != ExecutionStatus::NOT_STARTED)
        {
            return failClosed("Pre-READY failure disposition could not confirm the initial attempt history.");
        }

        // Authorize terminal failure only after all checks pass.
        LifecycleAuthorization failure_authorization{
            *operation_id,
            LifecycleState::VALIDATING,
            LifecycleState::FAILED,
            OperationFailureKind::PRE_EXECUTION_COORDINATION_FAILURE,
            std::string(reason_code)
        };

        const LifecycleTransitionResult failure_result = registered_operation->tryTransitionLifecycleState(failure_authorization);

        if (failure_result != LifecycleTransitionResult::TRANSITIONED)
        {
            return failClosed("Pre-READY Operation failure transition could not be confirmed.");
        }

        // Confirm the resulting terminal state and failure context.
        const bool disposition_confirmed = registered_operation->getLifecycleState() == LifecycleState::FAILED &&
            registered_operation->getFailureKind().has_value() &&
            *registered_operation->getFailureKind() == OperationFailureKind::PRE_EXECUTION_COORDINATION_FAILURE &&
            registered_operation->getFailureDetail().has_value() &&
            *registered_operation->getFailureDetail() == reason_code;

        if (!disposition_confirmed)
        {
            return failClosed("Pre-READY Operation failure disposition could not be confirmed.");
        }

        // The terminal failure disposition is confirmed.
        // No Runtime Coordination Hold is required.
        return true;
    }
    catch (...)
    {
        return failClosed("An exception prevented confirmation of the pre-READY Operation failure disposition.");
    }
};

            // The newly registered Operation must still be IDLE.
            try
            {

                   if (registered_operation->getLifecycleState() != LifecycleState::IDLE)
                   {
                      result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                      result.reason_codes.push_back("REGISTERED_OPERATION_INITIAL_STATE_INVALID");

                      activateCoordinationHold("A newly registered Operation did not retain the expected initial lifecycle state or attempt history.");

                      result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                      return result;
                   }
            }
            catch (...)
            {

                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back("REGISTERED_OPERATION_INITIAL_STATE_CHECK_EXCEPTION");

                const bool operation_failed = failRegisteredOperationCoordination(LifecycleState::IDLE, 0, "REGISTERED_OPERATION_INITIAL_STATE_CHECK_EXCEPTION");

                result.reason_codes.push_back(operation_failed ? "REGISTERED_OPERATION_TERMINALIZED" : "REGISTERED_OPERATION_TERMINALIZATION_FAILED");

                 return result;

            }
            // Runtime Controller authorizes IDLE -> VALIDATING.
            LifecycleTransitionResult transition_result{};

            try
            {

                LifecycleAuthorization lifecycle_authorization{*operation_id, LifecycleState::IDLE, LifecycleState::VALIDATING};

                transition_result = registered_operation->tryTransitionLifecycleState(lifecycle_authorization);
            }
            catch (...)
            {
                 result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                 result.reason_codes.push_back("OPERATION_INITIAL_LIFECYCLE_TRANSITION_EXCEPTION");

                 const bool operation_failed = failRegisteredOperationCoordination(LifecycleState::IDLE, 0, "OPERATION_INITIAL_LIFECYCLE_TRANSITION_EXCEPTION");

                 result.reason_codes.push_back(operation_failed ? "REGISTERED_OPERATION_TERMINALIZED" : "REGISTERED_OPERATION_TERMINALIZATION_FAILED");

                 return result;
            }

            if (transition_result != LifecycleTransitionResult::TRANSITIONED)
            {
                 result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                 result.reason_codes.push_back("OPERATION_INITIAL_LIFECYCLE_TRANSITION_FAILED");

                 const bool operation_failed = failRegisteredOperationCoordination(LifecycleState::IDLE, 0, "OPERATION_INITIAL_LIFECYCLE_TRANSITION_FAILED");

                 result.reason_codes.push_back(operation_failed ? "REGISTERED_OPERATION_TERMINALIZED" : "REGISTERED_OPERATION_TERMINALIZATION_FAILED");

                 return result;
            }

            // The first attempt must be created while
            // the Operation is in VALIDATING.
            try
            {
                if (registered_operation->getLifecycleState() != LifecycleState::VALIDATING)
                {
                    result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                    result.reason_codes.push_back("FIRST_ATTEMPT_OPERATION_NOT_VALIDATING");

                    activateCoordinationHold("A newly registered Operation did not retain the expected initial lifecycle state or attempt history.");

                    result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                    return result;
                }
            }
            catch (...)
            {
                  result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                  result.reason_codes.push_back("FIRST_ATTEMPT_LIFECYCLE_STATE_CHECK_EXCEPTION");

                  const bool operation_failed = failRegisteredOperationCoordination(LifecycleState::VALIDATING, 0, "FIRST_ATTEMPT_LIFECYCLE_STATE_CHECK_EXCEPTION");

                  result.reason_codes.push_back(operation_failed ? "REGISTERED_OPERATION_TERMINALIZED" : "REGISTERED_OPERATION_TERMINALIZATION_FAILED");

                  return result;
            }

            // A newly registered Operation must have no attempts.
            try
            {
                if (registered_operation->getAttemptCount() != 0)
                {
                    result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                    result.reason_codes.push_back("FIRST_ATTEMPT_INITIAL_COUNT_INVALID");

                    activateCoordinationHold("A newly registered Operation did not retain the expected initial lifecycle state or attempt history.");

                    result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                    return result;
                }
            }
            catch (...)
            {
                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back("FIRST_ATTEMPT_INITIAL_COUNT_CHECK_EXCEPTION");

                const bool operation_failed = failRegisteredOperationCoordination(LifecycleState::VALIDATING, 0, "FIRST_ATTEMPT_INITIAL_COUNT_CHECK_EXCEPTION");

                result.reason_codes.push_back(operation_failed ? "REGISTERED_OPERATION_TERMINALIZED" : "REGISTERED_OPERATION_TERMINALIZATION_FAILED");

                return result;
            }

           // Step 1: Generate the AttemptId.
           try
           {
               generated_attempt_id.emplace(identifier_provider_.nextAttemptId());
           }
           catch (...)
           {
               result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

               result.reason_codes.push_back("FIRST_ATTEMPT_ID_GENERATION_EXCEPTION");

               const bool operation_failed = failRegisteredOperationCoordination(LifecycleState::VALIDATING, 0, "FIRST_ATTEMPT_ID_GENERATION_EXCEPTION");

               result.reason_codes.push_back(operation_failed ? "REGISTERED_OPERATION_TERMINALIZED" : "REGISTERED_OPERATION_TERMINALIZATION_FAILED");

               return result;
           }

           // Step 2: Construct Runtime authorization and create the attempt.
           std::optional<AttemptCreationResult> attempt_creation_result{};

           try
           {
               AttemptCreationAuthorization attempt_authorization{*operation_id, *generated_attempt_id, LifecycleState::VALIDATING, 0};

               try
               {
                      attempt_creation_result.emplace(registered_operation->tryCreateAttempt(attempt_authorization));
               }
               catch (...)
               {
                      result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                      result.reason_codes.push_back("FIRST_ATTEMPT_CREATION_EXCEPTION");

                      const bool operation_failed = failRegisteredOperationCoordination(LifecycleState::VALIDATING, 0, "FIRST_ATTEMPT_CREATION_EXCEPTION");

                      result.reason_codes.push_back(operation_failed ? "REGISTERED_OPERATION_TERMINALIZED" : "REGISTERED_OPERATION_TERMINALIZATION_FAILED");

                      return result;

               }
           }
           catch (...)
           {
                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back("FIRST_ATTEMPT_AUTHORIZATION_CREATION_EXCEPTION");

                const bool operation_failed = failRegisteredOperationCoordination(LifecycleState::VALIDATING, 0, "FIRST_ATTEMPT_AUTHORIZATION_CREATION_EXCEPTION");

                result.reason_codes.push_back(operation_failed ? "REGISTERED_OPERATION_TERMINALIZED" : "REGISTERED_OPERATION_TERMINALIZATION_FAILED");

                return result;
           }

          // Step 3: Interpret the attempt-creation result.
          switch (*attempt_creation_result)
          {
               case AttemptCreationResult::CREATED:
               {
                        break;
               }

               case AttemptCreationResult::AUTHORIZATION_ALREADY_USED:
               {
                        result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                        result.reason_codes.push_back("FIRST_ATTEMPT_AUTHORIZATION_ALREADY_USED");

                        const bool operation_failed = failRegisteredOperationCoordination(LifecycleState::VALIDATING, 0, "FIRST_ATTEMPT_AUTHORIZATION_ALREADY_USED");

                        result.reason_codes.push_back(operation_failed ? "REGISTERED_OPERATION_TERMINALIZED" : "REGISTERED_OPERATION_TERMINALIZATION_FAILED");

                        return result;
               }

               case AttemptCreationResult::OPERATION_MISMATCH:
               {
                       result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                       result.reason_codes.push_back("FIRST_ATTEMPT_OPERATION_MISMATCH");

                       const bool operation_failed = failRegisteredOperationCoordination(LifecycleState::VALIDATING, 0, "FIRST_ATTEMPT_OPERATION_MISMATCH");

                       result.reason_codes.push_back(operation_failed ? "REGISTERED_OPERATION_TERMINALIZED" : "REGISTERED_OPERATION_TERMINALIZATION_FAILED");

                       return result;
               }

               case AttemptCreationResult::STALE_AUTHORIZATION:
               {
                      result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                      result.reason_codes.push_back("FIRST_ATTEMPT_AUTHORIZATION_STALE");

                      const bool operation_failed = failRegisteredOperationCoordination(LifecycleState::VALIDATING, 0, "FIRST_ATTEMPT_AUTHORIZATION_STALE");

                      result.reason_codes.push_back(operation_failed ? "REGISTERED_OPERATION_TERMINALIZED" : "REGISTERED_OPERATION_TERMINALIZATION_FAILED");

                      return result;
               }

               case AttemptCreationResult::OPERATION_STATE_NOT_ELIGIBLE:
               {
                     result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                     result.reason_codes.push_back("FIRST_ATTEMPT_OPERATION_NOT_VALIDATING");

                     const bool operation_failed = failRegisteredOperationCoordination(LifecycleState::VALIDATING, 0, "FIRST_ATTEMPT_OPERATION_NOT_VALIDATING");

                     result.reason_codes.push_back(operation_failed ? "REGISTERED_OPERATION_TERMINALIZED" : "REGISTERED_OPERATION_TERMINALIZATION_FAILED");

                     return result;
               }

               case AttemptCreationResult::DUPLICATE_ATTEMPT_ID:
               {
                     result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                     result.reason_codes.push_back("FIRST_ATTEMPT_ID_DUPLICATE");

                     const bool operation_failed = failRegisteredOperationCoordination(LifecycleState::VALIDATING, 0, "FIRST_ATTEMPT_ID_DUPLICATE");

                     result.reason_codes.push_back(operation_failed ? "REGISTERED_OPERATION_TERMINALIZED" : "REGISTERED_OPERATION_TERMINALIZATION_FAILED");

                     return result;
               }

               case AttemptCreationResult::ATTEMPT_NUMBER_EXHAUSTED:
               {
                     result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                     result.reason_codes.push_back("FIRST_ATTEMPT_NUMBER_EXHAUSTED");

                     const bool operation_failed = failRegisteredOperationCoordination(LifecycleState::VALIDATING, 0, "FIRST_ATTEMPT_NUMBER_EXHAUSTED");

                     result.reason_codes.push_back(operation_failed ? "REGISTERED_OPERATION_TERMINALIZED" : "REGISTERED_OPERATION_TERMINALIZATION_FAILED");

                     return result;
               }

               default:
               {
                     result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                     result.reason_codes.push_back("FIRST_ATTEMPT_CREATION_RESULT_INVALID");

                     const bool operation_failed = failRegisteredOperationCoordination(LifecycleState::VALIDATING, 0, "FIRST_ATTEMPT_CREATION_RESULT_INVALID");

                     result.reason_codes.push_back(operation_failed ? "REGISTERED_OPERATION_TERMINALIZED" : "REGISTERED_OPERATION_TERMINALIZATION_FAILED");

                     return result;
                }

          }

           // Step 4: Verify that the first attempt was associated.
           try
           {
               if (registered_operation->getAttemptCount() != 1)
               {
                     result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                     result.reason_codes.push_back("FIRST_ATTEMPT_ASSOCIATION_COUNT_INVALID");

                     activateCoordinationHold("A newly registered Operation did not retain the expected initial lifecycle state or attempt history.");

                     result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                     return result;
               }
            }
            catch (...)
            {
                     result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                     result.reason_codes.push_back("FIRST_ATTEMPT_ASSOCIATION_COUNT_CHECK_EXCEPTION");

                     if (failPreReadyCoordination("FIRST_ATTEMPT_ASSOCIATION_COUNT_CHECK_EXCEPTION"))
                     {
                         result.reason_codes.push_back("REGISTERED_OPERATION_TERMINALIZED");
                     }
                     else
                     {
                         result.reason_codes.push_back("REGISTERED_OPERATION_TERMINALIZATION_FAILED");
                     }

                     return result;
             }

            // Step 5: Verify that the Operation remains VALIDATING.
            try
            {
                if (registered_operation->getLifecycleState() != LifecycleState::VALIDATING)
                {
                     result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                     result.reason_codes.push_back("FIRST_ATTEMPT_LIFECYCLE_STATE_CHANGED");

                     activateCoordinationHold("A newly registered Operation did not retain the expected initial lifecycle state or attempt history.");

                     result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                     return result;
                 }
            }
            catch (...)
            {
                     result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                     result.reason_codes.push_back("FIRST_ATTEMPT_LIFECYCLE_STATE_CHECK_EXCEPTION");

                     if (failPreReadyCoordination("FIRST_ATTEMPT_LIFECYCLE_STATE_CHECK_EXCEPTION"))
                     {
                        result.reason_codes.push_back("REGISTERED_OPERATION_TERMINALIZED");
                     }
                     else
                     {
                        result.reason_codes.push_back("REGISTERED_OPERATION_TERMINALIZATION_FAILED");
                     }

                     return result;
            }


            // Stage 9: Verify consistency before READY.

            // The Operation must retain the exact original request
            // representations passed to processAction().
            const ActionIntent& stored_intent = registered_operation->getOriginalActionIntent();

            if (stored_intent.actionPayload() != intent.actionPayload())
            {
                return failFinalConsistencyValidation("OPERATION_ORIGINAL_ACTION_INTENT_MISMATCH");
            }

            if (stored_intent.expectedOutcome() != intent.expectedOutcome())
            {
                return failFinalConsistencyValidation("OPERATION_ORIGINAL_EXPECTED_OUTCOME_MISMATCH");
            }

            // The Operation must retain the exact validated objects
            // produced by the validation stage.
            try
            {
                if (registered_operation->getValidatedAction() != validation_result.validated_action)
                {
                   return failFinalConsistencyValidation("OPERATION_VALIDATED_ACTION_MISMATCH");
                }
            }
            catch (...)
            {
                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back("OPERATION_VALIDATED_ACTION_ACCESSOR_EXCEPTION");

                if (failPreReadyCoordination("OPERATION_VALIDATED_ACTION_ACCESSOR_EXCEPTION"))
                {
                    result.reason_codes.push_back("REGISTERED_OPERATION_TERMINALIZED");
                }
                else
                {
                     result.reason_codes.push_back("REGISTERED_OPERATION_TERMINALIZATION_FAILED");
                }

                return result;
            }

            try
            {
                if (registered_operation->getValidatedExpectedOutcome() != validation_result.validated_expected_outcome)
                {
                    return failFinalConsistencyValidation("OPERATION_VALIDATED_EXPECTED_OUTCOME_MISMATCH");
                }
            }
            catch (...)
            {
                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back("OPERATION_VALIDATED_EXPECTED_OUTCOME_ACCESSOR_EXCEPTION");

                if (failPreReadyCoordination("OPERATION_VALIDATED_EXPECTED_OUTCOME_ACCESSOR_EXCEPTION"))
                {
                   result.reason_codes.push_back("REGISTERED_OPERATION_TERMINALIZED");
                }
                else
                {
                   result.reason_codes.push_back("REGISTERED_OPERATION_TERMINALIZATION_FAILED");
                }

                return result;
            }

            // Create a detached snapshot for aggregate consistency checks.
            std::optional<OperationSnapshot> operation_snapshot{};

            try
            {
                operation_snapshot.emplace(registered_operation->createSnapshot());
            }
            catch (...)
            {
                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back("OPERATION_CONSISTENCY_SNAPSHOT_EXCEPTION");

                if (failPreReadyCoordination("OPERATION_CONSISTENCY_SNAPSHOT_EXCEPTION"))
                {
                    result.reason_codes.push_back("REGISTERED_OPERATION_TERMINALIZED");
                }
                else
                {
                    result.reason_codes.push_back("REGISTERED_OPERATION_TERMINALIZATION_FAILED");
                }

                return result;
            }

            if (operation_snapshot->operation_id != *operation_id)
            {
                return failFinalConsistencyValidation("OPERATION_SNAPSHOT_ID_MISMATCH");
            }

            if (operation_snapshot->failure_kind.has_value() || operation_snapshot->failure_detail.has_value())
            {
                return failFinalConsistencyValidation("OPERATION_SNAPSHOT_FAILURE_CONTEXT_UNEXPECTED");
            }

            if (operation_snapshot->lifecycle_state != LifecycleState::VALIDATING)
            {
                return failFinalConsistencyValidation("OPERATION_SNAPSHOT_LIFECYCLE_MISMATCH");
            }

            if (operation_snapshot->attempts.size() != 1)
            {
                return failFinalConsistencyValidation("OPERATION_SNAPSHOT_ATTEMPT_COUNT_MISMATCH");
            }

            try
            {
                if (registered_operation->getAttemptCount() != 1)
                {
                    return failFinalConsistencyValidation("OPERATION_SNAPSHOT_ATTEMPT_COUNT_MISMATCH");
                }
            }
            catch (...)
            {
                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back("OPERATION_SNAPSHOT_ATTEMPT_COUNT_CHECK_EXCEPTION");

                if (failPreReadyCoordination("OPERATION_SNAPSHOT_ATTEMPT_COUNT_CHECK_EXCEPTION"))
                {
                    result.reason_codes.push_back("REGISTERED_OPERATION_TERMINALIZED");
                }
                else
                {
                    result.reason_codes.push_back("REGISTERED_OPERATION_TERMINALIZATION_FAILED");
                }

                return result;
            }

            // Verify the first attempt's identity and numbering.
            const ExecutionAttemptSnapshot& first_attempt = operation_snapshot->attempts.front();

            if (first_attempt.attempt_id != *generated_attempt_id)
            {
                return failFinalConsistencyValidation("FIRST_ATTEMPT_ID_MISMATCH");
            }

            if (first_attempt.operation_id != *operation_id)
            {
                return failFinalConsistencyValidation("FIRST_ATTEMPT_OPERATION_ID_MISMATCH");
            }

            if (first_attempt.status != ExecutionStatus::NOT_STARTED)
            {
                return failFinalConsistencyValidation("FIRST_ATTEMPT_INITIAL_STATUS_INVALID");
            }

            if (first_attempt.attempt_number != 1)
            {
                return failFinalConsistencyValidation("FIRST_ATTEMPT_NUMBER_INVALID");
            }

            // Detached lookup must agree with the aggregate snapshot.
            std::optional<ExecutionAttemptSnapshot> registered_attempt{};

            try
            {
                const auto lookup_result = registered_operation->findAttempt(first_attempt.attempt_id);

                if (lookup_result.has_value())
                {
                    registered_attempt.emplace(*lookup_result);
                }
            }
            catch (...)
            {
                 result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                 result.reason_codes.push_back("FIRST_ATTEMPT_DETACHED_LOOKUP_EXCEPTION");

                 if (failPreReadyCoordination("FIRST_ATTEMPT_DETACHED_LOOKUP_EXCEPTION"))
                 {
                    result.reason_codes.push_back("REGISTERED_OPERATION_TERMINALIZED");
                 }
                 else
                 {
                    result.reason_codes.push_back("REGISTERED_OPERATION_TERMINALIZATION_FAILED");
                 }

                 return result;
            }

            if (!registered_attempt.has_value())
            {
                return failFinalConsistencyValidation("FIRST_ATTEMPT_DETACHED_LOOKUP_NOT_FOUND");
            }

            if (registered_attempt->attempt_id != first_attempt.attempt_id || registered_attempt->operation_id != first_attempt.operation_id ||
                registered_attempt->attempt_number != first_attempt.attempt_number || registered_attempt->status != first_attempt.status)
            {
                return failFinalConsistencyValidation("FIRST_ATTEMPT_SNAPSHOT_INCONSISTENT");
            }

            // Confirm the live Operation remains VALIDATING
            // before Runtime Controller authorizes READY.
            try
            {
                if (registered_operation->getLifecycleState() != LifecycleState::VALIDATING)
                {
                    return failFinalConsistencyValidation("OPERATION_STATE_CHANGED_BEFORE_READY");
                }
            }
            catch (...)
            {
                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back("OPERATION_STATE_CHECK_BEFORE_READY_EXCEPTION");

                if (failPreReadyCoordination("OPERATION_STATE_CHECK_BEFORE_READY_EXCEPTION"))
                {
                    result.reason_codes.push_back("REGISTERED_OPERATION_TERMINALIZED");
                }
                else
                {
                    result.reason_codes.push_back("REGISTERED_OPERATION_TERMINALIZATION_FAILED");
                }

                return result;
            }

            // Runtime Controller authorizes VALIDATING -> READY.
            try
            {
                LifecycleAuthorization ready_authorization{*operation_id, LifecycleState::VALIDATING, LifecycleState::READY};

                transition_result = registered_operation->tryTransitionLifecycleState(ready_authorization);
            }
            catch (...)
            {
                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back("OPERATION_READY_TRANSITION_EXCEPTION");

                if (failPreReadyCoordination("OPERATION_READY_TRANSITION_EXCEPTION"))
                {
                    result.reason_codes.push_back("REGISTERED_OPERATION_TERMINALIZED");
                }
                else
                {
                    result.reason_codes.push_back("REGISTERED_OPERATION_TERMINALIZATION_FAILED");
                }

                return result;
            }

            if (transition_result != LifecycleTransitionResult::TRANSITIONED)
            {
                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back("OPERATION_READY_TRANSITION_FAILED");

                if (failPreReadyCoordination("OPERATION_READY_TRANSITION_FAILED"))
                {
                    result.reason_codes.push_back("REGISTERED_OPERATION_TERMINALIZED");
                }
                else
                {
                    result.reason_codes.push_back("REGISTERED_OPERATION_TERMINALIZATION_FAILED");
                }

                return result;
            }

            auto failReadyOperation = [&](Operation& operation, OperationFailureKind failure_kind, const std::string& failure_detail) -> bool
            {
                auto failClosed = [&](const char* detail) -> bool
                {
                    activateCoordinationHold(detail);

                    result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                    return false;
                 };

             try
             {
             // Confirm the exact registered Operation identity.
             if (operation.getOperationId() != *operation_id)
             {
                 return failClosed("READY failure disposition could not confirm the Operation identity.");
             }

             if (&operation != registered_operation)
             {
                 return failClosed("READY failure disposition received an Operation pointer different from the registered Operation.");
             }

             // Confirm the exact lifecycle state.
             if (operation.getLifecycleState() != LifecycleState::READY)
             {
                 return failClosed("READY failure disposition could not confirm the READY lifecycle state.");
             }

             // Confirm exactly one initial attempt exists.
             if (operation.getAttemptCount() != 1 || !generated_attempt_id.has_value())
             {
                  return failClosed("READY failure disposition could not confirm the initial attempt count or identity.");
             }

             const auto attempt_lookup = operation.findAttempt(*generated_attempt_id);

             if (!attempt_lookup.has_value())
             {
                 return failClosed("READY failure disposition could not find the initial attempt.");
             }

             const ExecutionAttemptSnapshot& initial_attempt = *attempt_lookup;

             if (initial_attempt.attempt_id != *generated_attempt_id ||
                 initial_attempt.operation_id != *operation_id ||
                 initial_attempt.attempt_number != 1 ||
                 initial_attempt.status != ExecutionStatus::NOT_STARTED)
            {
                 return failClosed("READY failure disposition could not confirm the initial attempt history.");
            }

            // Confirm no pre-execution barrier has been retained.
            const std::string operation_key = operation_id->getValue();

           if (pending_pre_execution_barriers_.find(operation_key) != pending_pre_execution_barriers_.end())
           {
                return failClosed("READY failure disposition found a retained pre-execution barrier.");
           }

           if (std::find(pending_barrier_order_.begin(), pending_barrier_order_.end(), operation_key) != pending_barrier_order_.end())
           {
               return failClosed("READY failure disposition found an ordered pre-execution barrier entry.");
           }

           // Authorize terminal failure only after all checks pass.
           LifecycleAuthorization authorization{
            *operation_id,
            LifecycleState::READY,
            LifecycleState::FAILED,
            failure_kind,
            failure_detail
        };

            const LifecycleTransitionResult transition_result = operation.tryTransitionLifecycleState(authorization);

            if (transition_result != LifecycleTransitionResult::TRANSITIONED)
           {
                return failClosed( "READY Operation failure transition could not be confirmed.");
           }

           // Confirm the resulting terminal state and failure context.
           const bool disposition_confirmed = operation.getLifecycleState() == LifecycleState::FAILED &&
            operation.getFailureKind().has_value() &&
            *operation.getFailureKind() == failure_kind &&
            operation.getFailureDetail().has_value() &&
            *operation.getFailureDetail() == failure_detail;

        if (!disposition_confirmed)
        {
            return failClosed("READY Operation failure disposition could not be confirmed.");
        }

        // The terminal failure disposition is confirmed.
        // No Runtime Coordination Hold is required.
        return true;
        }
        catch (...)
        {
           return failClosed( "An exception prevented confirmation of the READY Operation failure disposition.");
        }
    };

            // Confirm the resulting lifecycle state.
            try
            {
                if (registered_operation->getLifecycleState() != LifecycleState::READY)
                {
                    result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                    result.reason_codes.push_back("OPERATION_READY_STATE_NOT_CONFIRMED");

                    return result;
                }
            }
            catch (...)
            {
                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back("OPERATION_READY_STATE_CHECK_EXCEPTION");

                const bool operation_failed = failReadyOperation(*registered_operation, OperationFailureKind::PRE_EXECUTION_COORDINATION_FAILURE,
                "OPERATION_READY_STATE_CHECK_EXCEPTION");

                result.reason_codes.push_back(operation_failed ? "REGISTERED_OPERATION_TERMINALIZED" : "REGISTERED_OPERATION_TERMINALIZATION_FAILED");

                return result;
            }

      auto failPreExecutionAppendDisposition = [&](Operation& operation, const std::string& failure_detail) -> bool
      {
         try
         {
            // Confirm the exact registered Operation identity.
            if (operation.getOperationId() != *operation_id || &operation != registered_operation)
            {
                return false;
            }

            // Confirm READY lifecycle and exactly one initial attempt.
            if (operation.getLifecycleState() != LifecycleState::READY || operation.getAttemptCount() != 1 || !generated_attempt_id.has_value())
            {
                return false;
            }

            // Confirm the initial attempt's identity and status.
            const auto attempt_lookup = operation.findAttempt(*generated_attempt_id);

            if (!attempt_lookup.has_value())
            {
               return false;
            }

            const ExecutionAttemptSnapshot& initial_attempt = *attempt_lookup;

            if (initial_attempt.attempt_id != *generated_attempt_id ||
            initial_attempt.operation_id != *operation_id ||
            initial_attempt.attempt_number != 1 ||
            initial_attempt.status != ExecutionStatus::NOT_STARTED)
            {
                return false;
            }

            const std::string operation_key = operation_id->getValue();

            // Unlike failReadyOperation, this path requires a retained barrier.
            const auto barrier_iterator = pending_pre_execution_barriers_.find(operation_key);

            if (barrier_iterator == pending_pre_execution_barriers_.end())
            {
               return false;
            }

            // Confirm that the retained event belongs to this Operation
            // and its initial attempt.
            const auto& payload = barrier_iterator->second.event.getData().payload;

            const auto* event = std::get_if<ExecutionAuthorizationIntentEvent>(&payload);

            if (event == nullptr || event->operation_id != *operation_id || event->attempt_id != *generated_attempt_id || event->attempt_number != 1)
            {
                return false;
            }

           // Confirm exactly one corresponding ordered-index entry.
           if (std::count(pending_barrier_order_.begin(), pending_barrier_order_.end(), operation_key) != 1)
           {
                return false;
           }

           // Authorize terminal failure only after all checks pass.
            LifecycleAuthorization authorization{
            *operation_id,
            LifecycleState::READY,
            LifecycleState::FAILED,
            OperationFailureKind::PRE_EXECUTION_EVENT_APPEND_FAILURE,
            failure_detail
            };

           const LifecycleTransitionResult transition_result = operation.tryTransitionLifecycleState(authorization);

           if (transition_result != LifecycleTransitionResult::TRANSITIONED)
           {
                return false;
           }

           // Confirm terminal state and exact failure context.
           return operation.getLifecycleState() == LifecycleState::FAILED &&
            operation.getFailureKind().has_value() &&
            *operation.getFailureKind() ==  OperationFailureKind::PRE_EXECUTION_EVENT_APPEND_FAILURE &&
            operation.getFailureDetail().has_value() &&
            *operation.getFailureDetail() == failure_detail;
       }
       catch (...)
       {
            return false;
       }
    };

            // Stage 10: Create and retain the required
            // pre-execution authorization-intent event.

            std::optional<PendingEvent> pending_event{};

            try
            {
                EventData event_data{EventDomain::RUNTIME, EventSource::RUNTIME_CONTROLLER, ExecutionAuthorizationIntentEvent{*operation_id, *generated_attempt_id, 1}
                };

                pending_event.emplace(event_logger_service_.createEvent(std::move(event_data)));
            }
            catch (...)
            {
                const bool operation_failed = failReadyOperation(*registered_operation, OperationFailureKind::PRE_EXECUTION_COORDINATION_FAILURE,
                    "PRE_EXECUTION_EVENT_CREATION_EXCEPTION");

                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back(operation_failed ? "PRE_EXECUTION_EVENT_CREATION_EXCEPTION" : "PRE_EXECUTION_EVENT_CREATION_FAILURE_DISPOSITION_FAILED");

                return result;
            }

            // Stage 11: Retain the PendingEvent and establish
            // deterministic barrier traversal order.

            std::string operation_key{};

            try
            {
                operation_key = operation_id->getValue();
            }
            catch (...)
            {
                const bool operation_failed = failReadyOperation(*registered_operation, OperationFailureKind::PRE_EXECUTION_COORDINATION_FAILURE,
                    "PRE_EXECUTION_BARRIER_KEY_CREATION_EXCEPTION");

                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back(operation_failed ? "PRE_EXECUTION_BARRIER_KEY_CREATION_EXCEPTION"
                        : "PRE_EXECUTION_BARRIER_KEY_CREATION_FAILURE_DISPOSITION_FAILED");

                return result;
            }

            if (pending_pre_execution_barriers_.find(operation_key) != pending_pre_execution_barriers_.end())
            {
                const bool operation_failed = failReadyOperation(*registered_operation, OperationFailureKind::PRE_EXECUTION_COORDINATION_FAILURE,
                    "PRE_EXECUTION_BARRIER_DUPLICATE_OPERATION_ID");

                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back(operation_failed ? "PRE_EXECUTION_BARRIER_DUPLICATE_OPERATION_ID"
                    : "PRE_EXECUTION_BARRIER_DUPLICATE_FAILURE_DISPOSITION_FAILED");

                return result;
            }

            decltype(pending_pre_execution_barriers_)::iterator barrier_iterator;

            try
            {

                const auto insertion_result = pending_pre_execution_barriers_.try_emplace(operation_key, PendingPreExecutionBarrier{std::move(*pending_event)});

                if (!insertion_result.second)
                {
                    const bool operation_failed = failReadyOperation(*registered_operation, OperationFailureKind::PRE_EXECUTION_COORDINATION_FAILURE,
                        "PRE_EXECUTION_BARRIER_MAP_INSERTION_INCONSISTENT");

                    result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                    result.reason_codes.push_back(operation_failed ? "PRE_EXECUTION_BARRIER_MAP_INSERTION_INCONSISTENT"
                            : "PRE_EXECUTION_BARRIER_MAP_INSERTION_FAILURE_DISPOSITION_FAILED");

                    return result;
                }

                barrier_iterator = insertion_result.first;
            }
            catch (...)
            {
                const bool operation_failed = failReadyOperation(*registered_operation, OperationFailureKind::PRE_EXECUTION_COORDINATION_FAILURE,
                    "PRE_EXECUTION_BARRIER_MAP_INSERTION_EXCEPTION");

                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back(operation_failed ? "PRE_EXECUTION_BARRIER_MAP_INSERTION_EXCEPTION"
                        : "PRE_EXECUTION_BARRIER_MAP_INSERTION_FAILURE_DISPOSITION_FAILED");

                return result;
            }

            // The map is authoritative. If ordered insertion fails,
            // roll back the map entry so the containers cannot drift.

            try
            {
                pending_barrier_order_.push_back(operation_key);
            }
            catch (...)
            {
                pending_pre_execution_barriers_.erase(barrier_iterator);

                const bool operation_failed = failReadyOperation(*registered_operation, OperationFailureKind::PRE_EXECUTION_COORDINATION_FAILURE,
                    "PRE_EXECUTION_BARRIER_ORDER_INSERTION_EXCEPTION");

                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back(operation_failed ? "PRE_EXECUTION_BARRIER_ORDER_INSERTION_EXCEPTION"
                        : "PRE_EXECUTION_BARRIER_ORDER_INSERTION_FAILURE_DISPOSITION_FAILED");

                return result;
            }

            // Stage 12: Submit the retained event.
            // The same PendingEvent must be reused for every retry.

            EventSubmissionResult submission_result{EventSubmissionStatus::SUBMISSION_FAILED};

            bool submission_exception = false;

            try
            {
                submission_result = event_logger_service_.submit(barrier_iterator->second.event);
            }
            catch (...)
            {
                submission_exception = true;
            }

            if (submission_exception)
            {
                barrier_iterator->second.state = PreExecutionBarrierState::SUBMISSION_REQUIRED;

                result.status = ActionProcessingStatus::PRE_EXECUTION_EVENT_PENDING;

                result.reason_codes.push_back("PRE_EXECUTION_EVENT_SUBMISSION_EXCEPTION");

                return result;
            }

            auto failPreExecutionAppend = [&](const std::string& failure_detail, const char* reason_code, const char* disposition_failure_reason,
            const char* barrier_order_missing_reason) -> bool
            {
                // Check the ordered index before changing the Operation.
                const auto order_iterator = std::find(pending_barrier_order_.begin(), pending_barrier_order_.end(), operation_key);

                const bool order_entry_found = order_iterator != pending_barrier_order_.end();

                // A definitive Logger failure requires terminal Operation failure.
                const bool operation_failed = failPreExecutionAppendDisposition(*registered_operation, failure_detail);

                if (!operation_failed)
                {
                   barrier_iterator->second.state = PreExecutionBarrierState::TERMINAL_FAILURE;

                   result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                   result.reason_codes.push_back(disposition_failure_reason);

                   activateCoordinationHold("A definitive pre-execution event failure could not be matched with a confirmed Operation failure disposition.");

                   result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                   return false;
                }

                // Operation failure is confirmed, but the ordered index is inconsistent.
                // Retain the barrier rather than partially retiring it.
                if (!order_entry_found)
                {
                   barrier_iterator->second.state = PreExecutionBarrierState::TERMINAL_FAILURE;

                   result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                   result.reason_codes.push_back(barrier_order_missing_reason);

                   activateCoordinationHold("Operation failure was confirmed, but its pre-execution barrier ordered-index entry is missing.");

                   result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                   return false;
                }

               // Both structures can now be retired consistently.
               pending_barrier_order_.erase(order_iterator);
               pending_pre_execution_barriers_.erase(barrier_iterator);

               result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

               result.reason_codes.push_back(reason_code);

               return true;
            };

            switch (submission_result.status)
            {
                case EventSubmissionStatus::QUEUED:
                case EventSubmissionStatus::ALREADY_QUEUED:
                {
                    barrier_iterator->second.state = PreExecutionBarrierState::APPEND_PENDING;

                    result.status = ActionProcessingStatus::PRE_EXECUTION_EVENT_PENDING;

                    result.reason_codes.push_back("PRE_EXECUTION_EVENT_APPEND_NOT_CONFIRMED");

                    return result;
                }

                case EventSubmissionStatus::SUBMISSION_FAILED:
                {
                    barrier_iterator->second.state = PreExecutionBarrierState::SUBMISSION_REQUIRED;

                    result.status = ActionProcessingStatus::PRE_EXECUTION_EVENT_PENDING;

                    result.reason_codes.push_back("PRE_EXECUTION_EVENT_SUBMISSION_NOT_ACCEPTED");

                    return result;
                }

                case EventSubmissionStatus::ALREADY_APPENDED:
                {
                    EventCompletionStatus completion_status{EventCompletionStatus::NOT_FOUND};

                    try
                    {
                        completion_status = event_logger_service_.getCompletionStatus(barrier_iterator->second.event.getEventId());
                    }
                    catch (...)
                    {
                        barrier_iterator->second.state = PreExecutionBarrierState::LOGGER_STATE_ERROR;

                        result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                        result.reason_codes.push_back("PRE_EXECUTION_EVENT_COMPLETION_QUERY_EXCEPTION");

                        activateCoordinationHold("The Logger reported an inconsistent completion state for the pre-execution authorization event.");

                        result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                        return result;
                    }

                    switch (completion_status)
                    {
                        case EventCompletionStatus::APPENDED:
                        {
                            barrier_iterator->second.state = PreExecutionBarrierState::APPEND_CONFIRMED;

                            result.status = ActionProcessingStatus::OPERATION_ACCEPTED;

                            return result;
                        }

                        case EventCompletionStatus::PENDING:
                        case EventCompletionStatus::OUTCOME_UNKNOWN:
                        {
                            barrier_iterator->second.state = PreExecutionBarrierState::APPEND_PENDING;

                            result.status = ActionProcessingStatus::PRE_EXECUTION_EVENT_PENDING;

                            result.reason_codes.push_back("PRE_EXECUTION_EVENT_APPEND_NOT_CONFIRMED");

                            return result;
                        }

                /*2*/   case EventCompletionStatus::TERMINAL_FAILURE:
                        {
                             failPreExecutionAppend("PRE_EXECUTION_EVENT_APPEND_TERMINAL_FAILURE", "PRE_EXECUTION_EVENT_APPEND_TERMINAL_FAILURE",
                             "PRE_EXECUTION_EVENT_APPEND_TERMINAL_FAILURE_DISPOSITION_FAILED","PRE_EXECUTION_EVENT_APPEND_TERMINAL_FAILURE_BARRIER_ORDER_ENTRY_MISSING"
                              );

                             return result;
                        }

                        case EventCompletionStatus::NOT_FOUND:
                        default:
                        {
                            barrier_iterator->second.state = PreExecutionBarrierState::LOGGER_STATE_ERROR;

                            result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                            result.reason_codes.push_back("PRE_EXECUTION_EVENT_COMPLETION_STATE_INCONSISTENT");

                            activateCoordinationHold("The Logger reported an inconsistent completion state for the pre-execution authorization event.");

                            result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                            return result;
                        }
                    }
                }

/*3*/                case EventSubmissionStatus::INVALID_EVENT:
                {
                     failPreExecutionAppend("PRE_EXECUTION_EVENT_INVALID", "PRE_EXECUTION_EVENT_INVALID", "PRE_EXECUTION_EVENT_INVALID_FAILURE_DISPOSITION_FAILED",
                     "PRE_EXECUTION_EVENT_INVALID_BARRIER_ORDER_ENTRY_MISSING");

                     return result;
                }

                case EventSubmissionStatus::EVENT_ID_CONFLICT:
                {
                     failPreExecutionAppend("PRE_EXECUTION_EVENT_ID_CONFLICT", "PRE_EXECUTION_EVENT_ID_CONFLICT",
                     "PRE_EXECUTION_EVENT_ID_CONFLICT_FAILURE_DISPOSITION_FAILED", "PRE_EXECUTION_EVENT_ID_CONFLICT_BARRIER_ORDER_ENTRY_MISSING");

                      return result;
                }

                default:
                {
                    barrier_iterator->second.state = PreExecutionBarrierState::LOGGER_STATE_ERROR;

                    result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                    result.reason_codes.push_back("PRE_EXECUTION_EVENT_SUBMISSION_RESULT_INVALID");

                    activateCoordinationHold("The Logger returned an unrecognized pre-execution event submission status.");

                    result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

                    return result;
                }
            }


        }

        case OperationRegistrationResult::NULL_OPERATION:
        {
            result.operation_id.reset();

            result.status = ActionProcessingStatus::OPERATION_REGISTRATION_ERROR;

            result.reason_codes.push_back("OPERATION_REGISTRY_RECEIVED_NULL_OPERATION");

            return result;
        }

        case OperationRegistrationResult::DUPLICATE_OPERATION_ID:
        {
            result.operation_id.reset();

            result.status = ActionProcessingStatus::OPERATION_REGISTRATION_ERROR;

            result.reason_codes.push_back("OPERATION_ID_ALREADY_REGISTERED");

            return result;
        }

        case OperationRegistrationResult::EVENT_APPEND_REJECTED:
        {
            result.operation_id.reset();

            result.status = ActionProcessingStatus::OPERATION_REGISTRATION_ERROR;

            result.reason_codes.push_back( "OPERATION_REGISTRATION_EVENT_APPEND_REJECTED");

            return result;
        }

        case OperationRegistrationResult::INVALID_EVENT:
        {
            result.operation_id.reset();

            result.status = ActionProcessingStatus::OPERATION_REGISTRATION_ERROR;

            result.reason_codes.push_back("OPERATION_REGISTRATION_EVENT_INVALID");

            return result;
        }

        default:
        {
            result.operation_id.reset();

            result.status = ActionProcessingStatus::OPERATION_REGISTRATION_ERROR;

            result.reason_codes.push_back("OPERATION_REGISTRATION_RESULT_INVALID");

            return result;
        }
    }

}

AdvancePendingOperationsResult RuntimeController::advancePendingOperations()
{
    AdvancePendingOperationsResult result{};

    if (runtime_coordination_hold_active_)
    {
        return result;
    }

    auto activateLoggerStateHold = [&](const char* reason) noexcept
    {
    try
    {
        (void)activateRuntimeCoordinationHold(reason);
    }
    catch (...)
    {
        // Preserve the local safety latch if Registry operations fail.
        runtime_coordination_hold_active_ = true;
    }
    };

    const std::size_t pending_count = pending_barrier_order_.size();

    result.submission_results.reserve(pending_count);

    result.barriers.reserve(pending_count);

    result.execution_results.reserve(pending_count);

    result.verification_results.reserve(pending_count);

    auto recordCoordinationFailure = [&](const OperationId& operation_id,
            std::optional<AttemptId> attempt_id,
            CoordinationFailureStage stage,
            LifecycleState expected_lifecycle_state,
            std::optional<ExecutionStatus> retained_execution_status,
            std::string detail,
            std::optional<verification::VerificationOutcome> retained_verification_outcome = std::nullopt)
    {
        result.coordination_failure.emplace(CoordinationFailure{
                operation_id,
                attempt_id,
                stage,
                expected_lifecycle_state,
                retained_execution_status,
                retained_verification_outcome,
                std::move(detail)});

        try
        {
            const RestrictionRegistrationResult hold_result = activateRuntimeCoordinationHold("Runtime coordination failure while advancing Operation " +
                    operation_id.getValue());

            switch (hold_result)
            {
                case RestrictionRegistrationResult::REGISTERED:
                    result.coordination_failure->detail += " Runtime coordination restriction is registered.";
                    break;

                case RestrictionRegistrationResult::PENDING:
                    result.coordination_failure->detail += " Runtime coordination restriction registration is pending; " "the local safety hold remains active.";
                    break;

                default:
                    result.coordination_failure->detail += " Runtime coordination restriction registration was not confirmed "
                        "by the Registry; the local safety hold remains active.";
                    break;
            }
        }
        catch (const std::exception& exception)
        {
            result.coordination_failure->detail += " Runtime coordination restriction activation threw: ";
            result.coordination_failure->detail += exception.what();
            result.coordination_failure->detail += ". The local safety hold remains active.";
        }
        catch (...)
        {
            result.coordination_failure->detail += " Runtime coordination restriction activation threw an unknown exception. "
                "The local safety hold remains active.";
        }
    };

    auto recordBarrierInvariantFailure = [&](
        const OperationId& operation_id,
        std::optional<AttemptId> attempt_id,
        LifecycleState expected_lifecycle_state,
        std::optional<ExecutionStatus> retained_execution_status,
        std::string detail)
    {
        recordCoordinationFailure(
            operation_id,
            std::move(attempt_id),
            CoordinationFailureStage::BARRIER_INVARIANT_VALIDATION,
            expected_lifecycle_state,
            retained_execution_status,
            std::move(detail));
    };

    auto invokeOperation = [&](auto&& operation_call,
                           const OperationId& operation_id,
                           std::optional<AttemptId> attempt_id,
                           CoordinationFailureStage stage,
                           LifecycleState expected_lifecycle_state,
                           std::optional<ExecutionStatus> retained_execution_status,
                           const std::string& context,
                           std::optional<verification::VerificationOutcome> retained_verification_outcome) -> std::optional<std::decay_t<decltype(operation_call())>>
    {
    using ReturnType = std::decay_t<decltype(operation_call())>;

    try
    {
        return ReturnType(operation_call());
    }
    catch (const std::exception& exception)
    {
        recordCoordinationFailure(
            operation_id,
            attempt_id,
            stage,
            expected_lifecycle_state,
            retained_execution_status,
            context + exception.what(),
            retained_verification_outcome);
    }
    catch (...)
    {
        recordCoordinationFailure(
            operation_id,
            attempt_id,
            stage,
            expected_lifecycle_state,
            retained_execution_status,
            context + "unknown exception.",
            retained_verification_outcome);
    }

    return std::nullopt;
    };

    auto retainReconciliationTarget = [&](
    const OperationId& operation_id,
    const AttemptId& attempt_id,
    LifecycleState expected_lifecycle_state,
    ExecutionStatus retained_execution_status,
    std::optional<verification::VerificationOutcome> retained_verification_outcome = std::nullopt) -> bool
    {
         const auto processing_record_iterator = operation_processing_records_.find(operation_id.getValue());

         if (processing_record_iterator == operation_processing_records_.end())
         {
                recordCoordinationFailure(
                     operation_id,
                     attempt_id,
                     CoordinationFailureStage::RECONCILIATION_CANDIDATE_VALIDATION,
                     expected_lifecycle_state,
                     retained_execution_status,
                     "Processing record is missing for an Operation requiring reconciliation.",
                     retained_verification_outcome);

                return false;
         }

         auto& processing_record = processing_record_iterator->second;

         if (processing_record.reconciliation_attempt_id.has_value() && *processing_record.reconciliation_attempt_id != attempt_id)
         {
               recordCoordinationFailure(
                      operation_id,
                      attempt_id,
                      CoordinationFailureStage::RECONCILIATION_CANDIDATE_VALIDATION,
                      expected_lifecycle_state,
                      retained_execution_status,
                      "A different AttemptId is already registered as the reconciliation target.",
                      retained_verification_outcome);

                return false;
         }

         if (!processing_record.reconciliation_attempt_id.has_value())
         {
            processing_record.reconciliation_attempt_id.emplace(attempt_id);
         }

         return true;
     };

           // Create and retain exactly one disposition event for an
    // authoritative Attempt disposition.
    //
    // This helper does not submit the event. Submission and
    // reconciliation are handled by the advancement pipeline.

    auto retainAttemptDispositionEvent =
    [&](Operation* operation,
        const OperationId& operation_id,
        const AttemptId& attempt_id,
        std::uint32_t attempt_number,
        ExecutionStatus expected_execution_status,
        std::optional<verification::VerificationOutcome> expected_verification_outcome,
        LifecycleState expected_lifecycle_state) -> bool
    {
        // Step 1: Build an unambiguous composite identity key.
        std::string operation_value;
        std::string attempt_value;
        std::string disposition_key;

        try
        {
            operation_value = operation_id.getValue();
            attempt_value = attempt_id.getValue();

            disposition_key =
                std::to_string(operation_value.size()) + ":" +
                operation_value +
                attempt_value;
        }
        catch (...)
        {
            return false;
        }

        // Step 2: Reject an existing identity.
        // A repeated request must not create another EventId.
        if (pending_attempt_disposition_events_.find(disposition_key) != pending_attempt_disposition_events_.end())
        {
            return false;
        }

        // Step 3: Obtain the authoritative Operation snapshot.
        if (operation == nullptr)
        {
            return false;
        }

        std::optional<OperationSnapshot> snapshot;

        try
        {
           snapshot.emplace(operation->createSnapshot());
        }
        catch (...)
        {
           return false;
        }
        // Step 4: Validate the authoritative Operation identity
        // and resulting lifecycle state.
        if (snapshot->operation_id != operation_id || snapshot->lifecycle_state != expected_lifecycle_state || attempt_number == 0U)
        {
            return false;
        }
        // Step 5: Locate and validate the exact Attempt.
        const ExecutionAttemptSnapshot* matched_attempt = nullptr;

        for (const ExecutionAttemptSnapshot& attempt : snapshot->attempts)
        {
            if (attempt.attempt_id == attempt_id)
            {
                if (matched_attempt != nullptr)
                {
                    return false;
                }

                matched_attempt = &attempt;
            }
        }

        if (matched_attempt == nullptr ||
            matched_attempt->operation_id != operation_id ||
            matched_attempt->attempt_number != attempt_number ||
            matched_attempt->status != expected_execution_status ||
            matched_attempt->verification_outcome != expected_verification_outcome)
        {
            return false;
        }

        // Step 6: Create the immutable PendingEvent.
        std::optional<PendingEvent> pending_event;

        try
        {
            EventData event_data{
                EventDomain::EXECUTION,
                EventSource::RUNTIME_CONTROLLER,
                OperationAttemptDispositionEvent{
                    operation_id,
                    attempt_id,
                    attempt_number,
                    matched_attempt->status,
                    matched_attempt->verification_outcome,
                    snapshot->lifecycle_state
                }
            };

            pending_event.emplace(event_logger_service_.createEvent(std::move(event_data)));
        }
        catch (...)
        {
            return false;
        }

        // Step 7: Retain the exact PendingEvent.
        try
        {
            const auto insertion = pending_attempt_disposition_events_.try_emplace(
                disposition_key,
                PendingAttemptDispositionEvent{
                    std::move(*pending_event)
                });

             return insertion.second;
        }
        catch (...)
        {
            return false;
        }
    };

    // Shared verification processing for normal execution and
    // reconciliation-confirmed execution success.
    //
    // The caller must first establish the Operation's VERIFYING
    // lifecycle state. This helper validates that precondition again.
    //
    // Returns:
    //   A verification outcome when processing succeeds.
    //   std::nullopt when a coordination failure is recorded.

    auto processConfirmedSuccessVerification = [&](
        Operation* operation,
        const OperationId& operation_id,
        const AttemptId& attempt_id,
        std::uint32_t attempt_number,
        const execution::ExecutionResult& execution_result,
        std::optional<verification::VerificationOutcome> expected_previous_outcome
    ) -> std::optional<verification::VerificationOutcome>
    {
        if (operation == nullptr)
        {
            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::VERIFICATION_PRECONDITION_VALIDATION,
                LifecycleState::VERIFYING,
                ExecutionStatus::SUCCEEDED,
                "Verification precondition failed: Operation pointer was null.",
                expected_previous_outcome);

            return std::nullopt;
        }

        // Step 1: Validate the execution result identity and outcome.

        if (execution_result.operationId() != operation_id ||
            execution_result.attemptId() != attempt_id ||
            execution_result.outcome() != execution::ExecutionOutcome::CONFIRMED_SUCCESS)
        {
            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::VERIFICATION_PRECONDITION_VALIDATION,
                LifecycleState::VERIFYING,
                ExecutionStatus::SUCCEEDED,
                "Verification precondition failed: ExecutionResult identity or outcome was invalid.",
                expected_previous_outcome);

            return std::nullopt;
        }

        // Step 2: Validate the Operation lifecycle.

        const auto lifecycle_state_result = invokeOperation([&]()
        {
            return operation->getLifecycleState();
        }, operation_id, attempt_id,
           CoordinationFailureStage::VERIFICATION_PRECONDITION_VALIDATION,
           LifecycleState::VERIFYING,
           ExecutionStatus::SUCCEEDED,
           "Operation::getLifecycleState() threw while validating the verification precondition: ",
           expected_previous_outcome);

        if (!lifecycle_state_result.has_value())
        {
            return std::nullopt;
        }

        if (*lifecycle_state_result != LifecycleState::VERIFYING)
        {
            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::VERIFICATION_PRECONDITION_VALIDATION,
                LifecycleState::VERIFYING,
                ExecutionStatus::SUCCEEDED,
                "Verification precondition failed: Operation was not in VERIFYING.",
                expected_previous_outcome);

            return std::nullopt;
        }

        // Step 3: Retrieve the Operation-owned validated expected outcome.

        const auto expected_outcome_result = invokeOperation([&]()
        {
            return operation->getValidatedExpectedOutcome();
        }, operation_id, attempt_id,
           CoordinationFailureStage::VERIFICATION_PRECONDITION_VALIDATION,
           LifecycleState::VERIFYING,
           ExecutionStatus::SUCCEEDED,
           "Operation::getValidatedExpectedOutcome() threw while preparing verification: ",
           expected_previous_outcome);

        if (!expected_outcome_result.has_value())
        {
            return std::nullopt;
        }

        const auto expected_outcome = *expected_outcome_result;

        if (!expected_outcome)
        {
            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::VERIFICATION_PRECONDITION_VALIDATION,
                LifecycleState::VERIFYING,
                ExecutionStatus::SUCCEEDED,
                "Verification precondition failed: Operation has no validated expected outcome.",
                expected_previous_outcome);

            return std::nullopt;
        }

        // Step 4: Retrieve and validate the exact attempt before
        // invoking the verifier.

        const auto attempt_result = invokeOperation([&]()
        {
            return operation->findAttempt(attempt_id);
        }, operation_id, attempt_id,
           CoordinationFailureStage::VERIFICATION_PRECONDITION_VALIDATION,
           LifecycleState::VERIFYING,
           ExecutionStatus::SUCCEEDED,
           "Operation::findAttempt() threw while validating the verification attempt: ",
           expected_previous_outcome);

        if (!attempt_result.has_value())
        {
            return std::nullopt;
        }

        if (!attempt_result->has_value())
        {
            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::VERIFICATION_PRECONDITION_VALIDATION,
                LifecycleState::VERIFYING,
                std::nullopt,
                "Verification precondition failed: Attempt was missing.",
                expected_previous_outcome);

            return std::nullopt;
        }

        const ExecutionAttemptSnapshot& attempt_snapshot = **attempt_result;

        if (attempt_snapshot.operation_id != operation_id ||
            attempt_snapshot.attempt_id != attempt_id ||
            attempt_snapshot.attempt_number != attempt_number ||
            attempt_snapshot.status != ExecutionStatus::SUCCEEDED ||
            attempt_snapshot.verification_outcome != expected_previous_outcome)
        {
            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::VERIFICATION_PRECONDITION_VALIDATION,
                LifecycleState::VERIFYING,
                attempt_snapshot.status,
                "Verification precondition failed: Attempt identity, status, or previously retained verification outcome was inconsistent.",
                attempt_snapshot.verification_outcome);

            return std::nullopt;
        }

        // Step 5: Invoke the EnvironmentVerifier.
        //
        // Verifier exceptions become ERROR outcomes. They must not
        // rewrite the confirmed execution status.

        verification::VerificationResult verification_result = [&]()
        {
            try
            {
                return environment_integration_->verifier().verify(
                    execution_result.operationId(),
                    execution_result.attemptId(),
                    *expected_outcome,
                    execution_result.evidence());
            }
            catch (...)
            {
                return verification::VerificationResult{
                    operation_id,
                    attempt_id,
                    verification::VerificationOutcome::ERROR
                };
            }
        }();

        // Step 6: Validate verifier result identity.

        if (verification_result.operationId() != operation_id ||
            verification_result.attemptId() != attempt_id)
        {
            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::VERIFICATION_OUTCOME_POSTCONDITION_VALIDATION,
                LifecycleState::VERIFYING,
                ExecutionStatus::SUCCEEDED,
                "Verifier returned a VerificationResult belonging to a different Operation or Attempt.");

            return std::nullopt;
        }

        // Step 7: Validate the returned verification outcome.

        switch (verification_result.outcome())
        {
            case verification::VerificationOutcome::MATCH:
            case verification::VerificationOutcome::MISMATCH:
            case verification::VerificationOutcome::UNABLE_TO_VERIFY:
            case verification::VerificationOutcome::ERROR:
            {
                break;
            }

            case verification::VerificationOutcome::NOT_APPLICABLE:
            default:
            {
                recordCoordinationFailure(
                    operation_id,
                    attempt_id,
                    CoordinationFailureStage::VERIFICATION_OUTCOME_POSTCONDITION_VALIDATION,
                    LifecycleState::VERIFYING,
                    ExecutionStatus::SUCCEEDED,
                    "Verifier contract violation: An invalid verification outcome was returned.");

                return std::nullopt;
            }
        }

        // Step 8: Retain the result in the advancement result.

        result.verification_results.push_back(std::move(verification_result));

        const verification::VerificationResult& retained_verification_result = result.verification_results.back();

        // Step 9: Update the Operation-owned attempt verification outcome.

        VerificationStatusUpdateAuthorization verification_authorization{
            operation_id,
            attempt_id,
            expected_previous_outcome,
            retained_verification_result.outcome()
        };

        const auto verification_update_result = invokeOperation([&]()
        {
            return operation->tryUpdateVerificationOutcome(verification_authorization);
        }, operation_id, attempt_id,
           CoordinationFailureStage::VERIFICATION_OUTCOME_UPDATE,
           LifecycleState::VERIFYING,
           ExecutionStatus::SUCCEEDED,
           "Operation::tryUpdateVerificationOutcome() threw while retaining the verification result: ",
           retained_verification_result.outcome());

        if (!verification_update_result.has_value())
        {
            return std::nullopt;
        }

        if (*verification_update_result != VerificationOutcomeUpdateResult::UPDATED)
        {
            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::VERIFICATION_OUTCOME_UPDATE,
                LifecycleState::VERIFYING,
                ExecutionStatus::SUCCEEDED,
                "Runtime could not retain the verifier's outcome in the execution attempt.",
                retained_verification_result.outcome());

            return std::nullopt;
        }

        // Step 10: Validate the retained verification outcome.

        const auto updated_attempt_result = invokeOperation([&]()
        {
            return operation->findAttempt(attempt_id);
        }, operation_id, attempt_id,
           CoordinationFailureStage::VERIFICATION_OUTCOME_POSTCONDITION_VALIDATION,
           LifecycleState::VERIFYING,
           ExecutionStatus::SUCCEEDED,
           "Operation::findAttempt() threw while validating the retained verification outcome: ",
           retained_verification_result.outcome());

        if (!updated_attempt_result.has_value())
        {
            return std::nullopt;
        }

        if (!updated_attempt_result->has_value())
        {
            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::VERIFICATION_OUTCOME_POSTCONDITION_VALIDATION,
                LifecycleState::VERIFYING,
                std::nullopt,
                "Verification postcondition failed: Attempt was missing after the verification update.",
                retained_verification_result.outcome());

            return std::nullopt;
        }

        const ExecutionAttemptSnapshot& updated_attempt = **updated_attempt_result;

        if (updated_attempt.operation_id != operation_id ||
            updated_attempt.attempt_id != attempt_id ||
            updated_attempt.attempt_number != attempt_number ||
            updated_attempt.status != ExecutionStatus::SUCCEEDED ||
            updated_attempt.verification_outcome != retained_verification_result.outcome())
        {
            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::VERIFICATION_OUTCOME_POSTCONDITION_VALIDATION,
                LifecycleState::VERIFYING,
                updated_attempt.status,
                "Verification postcondition failed: Attempt did not retain the requested verification outcome.",
                retained_verification_result.outcome());

            return std::nullopt;
        }

        // Step 11: Handle outcomes that have an established lifecycle
        // disposition at this stage.
        //
        // MISMATCH is returned to the caller for Recovery Policy handling.
        // It must not be treated as successful completion.

        if (retained_verification_result.outcome() == verification::VerificationOutcome::UNABLE_TO_VERIFY ||
            retained_verification_result.outcome() == verification::VerificationOutcome::ERROR)
        {
            LifecycleAuthorization reconciliation_authorization{
                operation_id,
                LifecycleState::VERIFYING,
                LifecycleState::RECONCILING
            };

            const auto transition_result = invokeOperation([&]()
            {
                return operation->tryTransitionLifecycleState(reconciliation_authorization);
            }, operation_id, attempt_id,
               CoordinationFailureStage::VERIFICATION_RESULT_LIFECYCLE_TRANSITION,
               LifecycleState::VERIFYING,
               ExecutionStatus::SUCCEEDED,
               "Operation::tryTransitionLifecycleState() threw while entering RECONCILING: ",
               retained_verification_result.outcome());

            if (!transition_result.has_value())
            {
                return std::nullopt;
            }

            if (*transition_result != LifecycleTransitionResult::TRANSITIONED)
            {
                recordCoordinationFailure(
                    operation_id,
                    attempt_id,
                    CoordinationFailureStage::VERIFICATION_RESULT_LIFECYCLE_TRANSITION,
                    LifecycleState::VERIFYING,
                    ExecutionStatus::SUCCEEDED,
                    "Operation failed to transition from VERIFYING to RECONCILING.",
                    retained_verification_result.outcome());

                return std::nullopt;
            }

            const auto resulting_state = invokeOperation([&]()
            {
                return operation->getLifecycleState();
            }, operation_id, attempt_id,
               CoordinationFailureStage::VERIFICATION_RESULT_LIFECYCLE_TRANSITION,
               LifecycleState::RECONCILING,
               ExecutionStatus::SUCCEEDED,
               "Operation::getLifecycleState() threw while validating RECONCILING: ",
               retained_verification_result.outcome());

            if (!resulting_state.has_value())
            {
                return std::nullopt;
            }

            if (*resulting_state != LifecycleState::RECONCILING)
            {
                recordCoordinationFailure(
                    operation_id,
                    attempt_id,
                    CoordinationFailureStage::VERIFICATION_RESULT_LIFECYCLE_TRANSITION,
                    LifecycleState::RECONCILING,
                    ExecutionStatus::SUCCEEDED,
                    "Verification postcondition failed: Operation did not retain RECONCILING.",
                    retained_verification_result.outcome());

                return std::nullopt;
            }

            if (!retainReconciliationTarget(
                    operation_id,
                    attempt_id,
                    LifecycleState::RECONCILING,
                    ExecutionStatus::SUCCEEDED,
                    retained_verification_result.outcome()))
            {
                return std::nullopt;
            }
        }
        else if (retained_verification_result.outcome() == verification::VerificationOutcome::MATCH)
        {
            LifecycleAuthorization completion_authorization{
                operation_id,
                LifecycleState::VERIFYING,
                LifecycleState::COMPLETED
            };

            const auto transition_result = invokeOperation([&]()
            {
                return operation->tryTransitionLifecycleState(completion_authorization);
            }, operation_id, attempt_id,
               CoordinationFailureStage::VERIFICATION_RESULT_LIFECYCLE_TRANSITION,
               LifecycleState::VERIFYING,
               ExecutionStatus::SUCCEEDED,
               "Operation::tryTransitionLifecycleState() threw while completing MATCH verification: ",
               retained_verification_result.outcome());

            if (!transition_result.has_value())
            {
                return std::nullopt;
            }

            if (*transition_result != LifecycleTransitionResult::TRANSITIONED)
            {
                recordCoordinationFailure(
                    operation_id,
                    attempt_id,
                    CoordinationFailureStage::VERIFICATION_RESULT_LIFECYCLE_TRANSITION,
                    LifecycleState::VERIFYING,
                    ExecutionStatus::SUCCEEDED,
                    "Operation failed to transition from VERIFYING to COMPLETED.",
                    retained_verification_result.outcome());

                return std::nullopt;
            }

            const auto resulting_state = invokeOperation([&]()
            {
                return operation->getLifecycleState();
            }, operation_id, attempt_id,
               CoordinationFailureStage::VERIFICATION_RESULT_LIFECYCLE_TRANSITION,
               LifecycleState::COMPLETED,
               ExecutionStatus::SUCCEEDED,
               "Operation::getLifecycleState() threw while validating COMPLETED: ",
               retained_verification_result.outcome());

            if (!resulting_state.has_value())
            {
                return std::nullopt;
            }

            if (*resulting_state != LifecycleState::COMPLETED)
            {
                recordCoordinationFailure(
                    operation_id,
                    attempt_id,
                    CoordinationFailureStage::VERIFICATION_RESULT_LIFECYCLE_TRANSITION,
                    LifecycleState::COMPLETED,
                    ExecutionStatus::SUCCEEDED,
                    "Verification postcondition failed: Operation did not retain COMPLETED.",
                    retained_verification_result.outcome());

                return std::nullopt;
            }

            if (!retainAttemptDispositionEvent(
                       operation,
                       operation_id,
                       attempt_id,
                       attempt_number,
                       ExecutionStatus::SUCCEEDED,
                       verification::VerificationOutcome::MATCH,
                       LifecycleState::COMPLETED))
            {
                recordCoordinationFailure(
                      operation_id,
                      attempt_id,
                      CoordinationFailureStage::VERIFICATION_RESULT_LIFECYCLE_TRANSITION,
                      LifecycleState::COMPLETED,
                      ExecutionStatus::SUCCEEDED,
                      "Runtime could not retain the confirmed-success Attempt disposition event.",
                      verification::VerificationOutcome::MATCH);

                 return std::nullopt;
            }
        }

        return retained_verification_result.outcome();
    };

    auto prepareApprovedRetry = [&](
    Operation* operation,
    const OperationId& operation_id,
    const AttemptId& previous_attempt_id,
    std::uint32_t previous_attempt_number,
    const execution::ExecutionResult& execution_result,
    execution::ExecutionOutcome expected_execution_outcome,
    const recovery::RecoveryDecision& recovery_decision,
    ExecutionStatus expected_previous_status,
    std::optional<verification::VerificationOutcome> expected_verification_outcome,
    CoordinationFailureStage failure_stage) -> std::optional<AttemptId>
{
    const auto fail = [&](const std::string& detail) -> std::optional<AttemptId>
    {
        recordCoordinationFailure(
            operation_id,
            previous_attempt_id,
            failure_stage,
            LifecycleState::RECOVERING,
            expected_previous_status,
            detail,
            expected_verification_outcome
        );

        return std::nullopt;
    };

    // Step 1: Require an explicit Recovery Policy approval.
    if (recovery_decision.decisionType() != recovery::RecoveryDecisionType::RETRY_APPROVED)
    {
        return fail("Retry preparation received a decision other than RETRY_APPROVED.");
    }

    // Step 2: Revalidate authoritative execution identity and safety.
    const auto retry_safety = assessRetrySafety(execution_result, expected_execution_outcome);

    if (!retry_safety.has_value() || *retry_safety != recovery::RetrySafety::SAFE || execution_result.operationId() != operation_id ||
        execution_result.attemptId() != previous_attempt_id)
    {
        return fail("Retry preparation could not establish exact execution identity and confirmed retry safety.");
    }

    // Step 3: Validate the Operation and previous Attempt.
    std::optional<OperationSnapshot> before_creation;

    try
    {
      if (operation == nullptr)
       {
          return fail("Retry preparation received a null Operation.");
       }

       before_creation.emplace(operation->createSnapshot());
    }
    catch (...)
   {
          return fail("Operation snapshot failed before retry Attempt creation.");
   }

   if (before_creation->operation_id != operation_id ||
       before_creation->lifecycle_state != LifecycleState::RECOVERING ||
       before_creation->attempts.empty())
  {
         return fail("Operation identity, lifecycle, or Attempt history is invalid before retry creation.");
  }

  const std::size_t previous_attempt_count = before_creation->attempts.size();

  const ExecutionAttemptSnapshot& previous_attempt = before_creation->attempts.back();

    if (previous_attempt.operation_id != operation_id ||
        previous_attempt.attempt_id != previous_attempt_id ||
        previous_attempt.attempt_number != previous_attempt_number ||
        previous_attempt.status != expected_previous_status ||
        previous_attempt.verification_outcome != expected_verification_outcome)
    {
        return fail("The latest retained Attempt does not match the expected retry evidence.");
    }

    // Step 4: Check Attempt-number capacity before deriving the next number.
    constexpr std::uint32_t maximum_attempt_number = std::numeric_limits<std::uint32_t>::max();

    if (previous_attempt_count >= static_cast<std::size_t>(maximum_attempt_number))
    {
        return fail("Retry Attempt-number capacity is exhausted.");
    }

    const std::uint32_t expected_new_attempt_number = static_cast<std::uint32_t>(previous_attempt_count) + 1U;

    // Step 5: Obtain a fresh Attempt identity.
    std::optional<AttemptId> new_attempt_id;

    try
    {
        new_attempt_id.emplace(identifier_provider_.nextAttemptId());
    }
    catch (...)
    {
        return fail("IdentifierProvider failed to generate a retry AttemptId.");
    }

    // Step 6: Runtime authorizes Operation-owned Attempt creation.
    AttemptCreationResult creation_result{};

    try
    {
        AttemptCreationAuthorization authorization{
            operation_id,
            *new_attempt_id,
            LifecycleState::RECOVERING,
            previous_attempt_count
        };

        creation_result = operation->tryCreateAttempt(authorization);
    }
    catch (...)
    {
        return fail("Retry Attempt creation threw an exception.");
    }

    if (creation_result != AttemptCreationResult::CREATED)
    {
        return fail("Operation rejected Runtime-authorized retry Attempt creation.");
    }

    // Step 7: Verify the newly retained Attempt before changing lifecycle.
    std::optional<OperationSnapshot> after_creation;

    try
    {
       after_creation.emplace(operation->createSnapshot());
    }
    catch (...)
    {
        return fail("Operation snapshot failed after retry Attempt creation.");
    }

    if (after_creation->operation_id != operation_id ||
        after_creation->lifecycle_state != LifecycleState::RECOVERING ||
        after_creation->attempts.size() != previous_attempt_count + 1U)
    {
        return fail("Retry Attempt creation postcondition failed.");
    }

    const ExecutionAttemptSnapshot& new_attempt = after_creation->attempts.back();

    if (new_attempt.operation_id != operation_id ||
        new_attempt.attempt_id != *new_attempt_id ||
        new_attempt.attempt_number != expected_new_attempt_number ||
        new_attempt.status != ExecutionStatus::NOT_STARTED ||
        new_attempt.verification_outcome.has_value())
    {
        return fail("New retry Attempt identity or initial state is inconsistent.");
    }

    // Step 8: Runtime authorizes RECOVERING -> READY.
    LifecycleTransitionResult transition_result{};

    try
    {
        LifecycleAuthorization authorization{
            operation_id,
            LifecycleState::RECOVERING,
            LifecycleState::READY
        };

        transition_result = operation->tryTransitionLifecycleState(authorization);
    }
    catch (...)
    {
        return fail("Lifecycle transition threw after retry Attempt creation.");
    }

    if (transition_result != LifecycleTransitionResult::TRANSITIONED)
    {
        return fail("Operation could not transition from RECOVERING to READY after retry Attempt creation.");
    }

    // Step 9: Verify the complete retry-preparation postcondition.
    std::optional<OperationSnapshot> final_snapshot;

    try
    {
        final_snapshot.emplace(operation->createSnapshot());
    }
    catch (...)
    {
        return fail("Final Operation snapshot failed after retry preparation.");
    }

    if (final_snapshot->operation_id != operation_id ||
        final_snapshot->lifecycle_state != LifecycleState::READY ||
        final_snapshot->attempts.size() != previous_attempt_count + 1U)
    {
        return fail("Final retry-preparation lifecycle or Attempt-count postcondition failed.");
    }

    const ExecutionAttemptSnapshot& final_attempt = final_snapshot->attempts.back();

    if (final_attempt.operation_id != operation_id ||
        final_attempt.attempt_id != *new_attempt_id ||
        final_attempt.attempt_number != expected_new_attempt_number ||
        final_attempt.status != ExecutionStatus::NOT_STARTED ||
        final_attempt.verification_outcome.has_value())
    {
        return fail("Final retry Attempt postcondition failed.");
    }

    return new_attempt_id;
};



auto retainApprovedRetryBarrier = [&](
    Operation* operation,
    const OperationId& operation_id,
    const AttemptId& attempt_id) -> bool
{
    // A barrier-creation failure must never leave a retry
    // Operation READY without a corresponding authorization event.
   const std::string operation_key = operation_id.getValue();

    const auto fail = [&](const std::string& detail) -> bool
    {
      bool failure_disposition_confirmed = false;

      try
      {
        if (operation != nullptr)
        {
            const OperationSnapshot snapshot = operation->createSnapshot();

            const std::size_t attempt_count = snapshot.attempts.size();

            const bool attempt_count_valid = attempt_count > 1U &&
                attempt_count <= static_cast<std::size_t>(
                    std::numeric_limits<std::uint32_t>::max());

            const bool map_entry_exists = pending_pre_execution_barriers_.find(operation_key) != pending_pre_execution_barriers_.end();

            const bool order_entry_exists =
                std::find(
                    pending_barrier_order_.begin(),
                    pending_barrier_order_.end(),
                    operation_key
                ) != pending_barrier_order_.end();

            if (snapshot.operation_id == operation_id &&
                snapshot.lifecycle_state == LifecycleState::READY &&
                attempt_count_valid &&
                !map_entry_exists &&
                !order_entry_exists)
            {
                const ExecutionAttemptSnapshot& attempt = snapshot.attempts.back();

                if (attempt.operation_id == operation_id &&
                    attempt.attempt_id == attempt_id &&
                    attempt.attempt_number == static_cast<std::uint32_t>(attempt_count) &&
                    attempt.status == ExecutionStatus::NOT_STARTED &&
                    !attempt.verification_outcome.has_value())
                {
                    LifecycleAuthorization authorization{
                        operation_id,
                        LifecycleState::READY,
                        LifecycleState::FAILED,
                        OperationFailureKind::PRE_EXECUTION_COORDINATION_FAILURE,
                        detail
                    };

                    const auto transition = operation->tryTransitionLifecycleState(authorization);

                    if (transition == LifecycleTransitionResult::TRANSITIONED)
                    {
                        const OperationSnapshot final_snapshot = operation->createSnapshot();

                        const std::size_t final_attempt_count = final_snapshot.attempts.size();

                        const bool final_attempt_count_valid = final_attempt_count > 1U &&
                            final_attempt_count <= static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max());

                        if (final_snapshot.operation_id == operation_id &&
                            final_snapshot.lifecycle_state == LifecycleState::FAILED &&
                            final_snapshot.failure_kind.has_value() &&
                            *final_snapshot.failure_kind == OperationFailureKind::PRE_EXECUTION_COORDINATION_FAILURE &&
                            final_snapshot.failure_detail.has_value() &&
                            *final_snapshot.failure_detail == detail &&
                            final_attempt_count_valid)
                        {
                            const ExecutionAttemptSnapshot& final_attempt = final_snapshot.attempts.back();

                            failure_disposition_confirmed = final_attempt.operation_id == operation_id &&
                                final_attempt.attempt_id == attempt_id &&
                                final_attempt.attempt_number == static_cast<std::uint32_t>(final_attempt_count) &&
                                final_attempt.status == ExecutionStatus::NOT_STARTED &&
                                !final_attempt.verification_outcome.has_value();
                        }
                    }
                }
            }
        }
    }
    catch (...)
    {
        failure_disposition_confirmed = false;
    }

    if (!failure_disposition_confirmed)
    {
        recordCoordinationFailure(
            operation_id,
            attempt_id,
            CoordinationFailureStage::BARRIER_INVARIANT_VALIDATION,
            LifecycleState::READY,
            ExecutionStatus::NOT_STARTED,
            "Retry pre-execution barrier creation failed, and Runtime "
            "could not confirm a terminal Operation failure disposition. " +
                detail
        );
    }

    return false;
};

    // Step 1: Validate the newly prepared retry Attempt.
    if (operation == nullptr)
    {
        recordCoordinationFailure(
            operation_id,
            attempt_id,
            CoordinationFailureStage::BARRIER_INVARIANT_VALIDATION,
            LifecycleState::READY,
            ExecutionStatus::NOT_STARTED,
            "Retry barrier creation received a null Operation."
        );

        return false;
    }

    std::optional<OperationSnapshot> snapshot;

    try
    {
        snapshot.emplace(operation->createSnapshot());
    }
    catch (...)
    {
        return fail("Operation snapshot failed during retry barrier creation.");
    }

    if (snapshot->operation_id != operation_id ||
        snapshot->lifecycle_state != LifecycleState::READY ||
        snapshot->attempts.size() < 2U ||
        snapshot->attempts.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max()))
    {
        return fail("Operation identity, lifecycle, or retry Attempt count is invalid.");
    }

    const ExecutionAttemptSnapshot& attempt = snapshot->attempts.back();

    if (attempt.operation_id != operation_id ||
        attempt.attempt_id != attempt_id ||
        attempt.attempt_number != static_cast<std::uint32_t>(snapshot->attempts.size()) ||
        attempt.status != ExecutionStatus::NOT_STARTED ||
        attempt.verification_outcome.has_value())
    {
        return fail("The latest retry Attempt does not match its expected initial state.");
    }

    const std::uint32_t attempt_number = attempt.attempt_number;

    // Step 2: Confirm that neither barrier container already
    // contains an entry for this Operation.

    const bool map_entry_exists = pending_pre_execution_barriers_.find(operation_key) != pending_pre_execution_barriers_.end();

    const bool order_entry_exists =
          std::find(
              pending_barrier_order_.begin(),
              pending_barrier_order_.end(),
              operation_key) != pending_barrier_order_.end();

     if (map_entry_exists || order_entry_exists)
     {
         return fail("A pre-execution barrier already exists for the retry Operation.");
     }

    // Step 3: Create a fresh authorization-intent event.
    std::optional<PendingEvent> pending_event;

    try
    {
        EventData event_data{
            EventDomain::RUNTIME,
            EventSource::RUNTIME_CONTROLLER,
            ExecutionAuthorizationIntentEvent{
                operation_id,
                attempt_id,
                attempt_number
            }
        };

        pending_event.emplace(event_logger_service_.createEvent(std::move(event_data)));
    }
    catch (...)
    {
        return fail("Event Logger failed to create the retry authorization-intent event.");
    }

    // Step 4: Retain the exact PendingEvent.
    decltype(pending_pre_execution_barriers_)::iterator barrier_iterator;

    try
    {
        const auto insertion = pending_pre_execution_barriers_.try_emplace(operation_key, PendingPreExecutionBarrier{std::move(*pending_event)});

        if (!insertion.second)
        {
            return fail("Retry barrier map insertion unexpectedly found an existing entry.");
        }

        barrier_iterator = insertion.first;
    }
    catch (...)
    {
        return fail("Retry barrier map insertion failed.");
    }

    // Step 5: Establish deterministic traversal order.
    try
    {
        pending_barrier_order_.push_back(operation_key);
    }
    catch (...)
    {
        // Roll back the map insertion to preserve the one-to-one invariant.
        pending_pre_execution_barriers_.erase(barrier_iterator);

        return fail("Retry barrier ordered-index insertion failed.");
    }

    // Step 6: Retain the event without submitting it here.
    // The normal advancement pipeline submits this exact PendingEvent.
    return true;
};


enum class ConfirmedFailureRecoveryResult
{
    RETRY_PREPARED,
    FAILED_FINALIZED,
    COORDINATION_FAILURE
};

auto processConfirmedExecutionFailureRecovery = [&](
    Operation* operation,
    const OperationId& operation_id,
    const AttemptId& attempt_id,
    std::uint32_t attempt_number,
    const execution::ExecutionResult& execution_result,
    CoordinationFailureStage failure_stage) -> ConfirmedFailureRecoveryResult
{
    const auto fail = [&](const std::string& detail,
                          LifecycleState expected_lifecycle = LifecycleState::RECOVERING) -> ConfirmedFailureRecoveryResult
    {
        recordCoordinationFailure(
            operation_id,
            attempt_id,
            failure_stage,
            expected_lifecycle,
            ExecutionStatus::FAILED,
            detail,
            verification::VerificationOutcome::NOT_APPLICABLE);

        return ConfirmedFailureRecoveryResult::COORDINATION_FAILURE;
    };

    // 1. Validate the Operation and authoritative execution evidence.
    if (operation == nullptr ||
        execution_result.operationId() != operation_id ||
        execution_result.attemptId() != attempt_id ||
        execution_result.outcome() != execution::ExecutionOutcome::CONFIRMED_FAILURE)
    {
        return fail("Confirmed-failure recovery received invalid Operation or execution evidence.");
    }

    const auto retry_safety = assessRetrySafety(
        execution_result,
        execution::ExecutionOutcome::CONFIRMED_FAILURE);

    if (!retry_safety.has_value())
    {
        return fail("Confirmed-failure recovery could not establish retry safety.");
    }

    // 2. Validate the exact retained failed Attempt.
    const auto attempt_result = invokeOperation([&]()
    {
        return operation->findAttempt(attempt_id);
    }, operation_id, attempt_id, failure_stage,
       LifecycleState::RECOVERING, ExecutionStatus::FAILED,
       "Attempt lookup threw during confirmed-failure recovery: ",
       verification::VerificationOutcome::NOT_APPLICABLE);

    if (!attempt_result.has_value())
    {
        return ConfirmedFailureRecoveryResult::COORDINATION_FAILURE;
    }

    if (!attempt_result->has_value())
    {
        return fail("Confirmed-failure recovery could not find the exact Attempt.");
    }

    const ExecutionAttemptSnapshot& attempt = **attempt_result;

    if (attempt.operation_id != operation_id ||
        attempt.attempt_id != attempt_id ||
        attempt.attempt_number != attempt_number ||
        attempt.status != ExecutionStatus::FAILED ||
        !attempt.verification_outcome.has_value() ||
        *attempt.verification_outcome !=
            verification::VerificationOutcome::NOT_APPLICABLE)
    {
        return fail("Confirmed-failure recovery found inconsistent Attempt identity or retained outcomes.");
    }

    // 3. Validate the cumulative Attempt count.
    const auto attempts_used = invokeOperation([&]()
    {
        return operation->getAttemptCount();
    }, operation_id, attempt_id, failure_stage,
       LifecycleState::RECOVERING, ExecutionStatus::FAILED,
       "Attempt count lookup threw during confirmed-failure recovery: ",
       verification::VerificationOutcome::NOT_APPLICABLE);

    if (!attempts_used.has_value())
    {
        return ConfirmedFailureRecoveryResult::COORDINATION_FAILURE;
    }

    if (*attempts_used == 0 || *attempts_used != static_cast<std::size_t>(attempt_number))
    {
        return fail("Operation Attempt count is inconsistent with the confirmed failed Attempt.");
    }

    // 4. Evaluate the confirmed failure through Recovery Policy.
    std::optional<recovery::RecoveryDecision> recovery_decision;

    try
    {
        const recovery::RecoveryDecisionContext recovery_context{
            recovery::RecoveryFailureClass::CONFIRMED_EXECUTION_FAILURE,
            *retry_safety,
            static_cast<std::uint32_t>(*attempts_used)
        };

        recovery_decision.emplace(recovery_policy_.evaluate(recovery_context));
    }
    catch (const std::exception& exception)
    {
        return fail(
            std::string("RecoveryPolicy::evaluate() threw during confirmed-failure recovery: ") +
            exception.what());
    }
    catch (...)
    {
        return fail("RecoveryPolicy::evaluate() threw an unknown exception during confirmed-failure recovery.");
    }

    if (!recovery_decision.has_value())
    {
        return fail("Recovery Policy returned no decision during confirmed-failure recovery.");
    }

    // 5. Prepare an approved retry. Do not execute it here.
    if (recovery_decision->decisionType() == recovery::RecoveryDecisionType::RETRY_APPROVED)
    {
        const auto new_attempt_id = prepareApprovedRetry(
            operation,
            operation_id,
            attempt_id,
            attempt_number,
            execution_result,
            execution::ExecutionOutcome::CONFIRMED_FAILURE,
            *recovery_decision,
            ExecutionStatus::FAILED,
            verification::VerificationOutcome::NOT_APPLICABLE,
            failure_stage);

        if (!new_attempt_id.has_value())
        {
            return ConfirmedFailureRecoveryResult::COORDINATION_FAILURE;
        }

        if (!retainApprovedRetryBarrier(
                operation,
                operation_id,
                *new_attempt_id))
        {
            return ConfirmedFailureRecoveryResult::COORDINATION_FAILURE;
        }

        if (!retainAttemptDispositionEvent(
                     operation,
                     operation_id,
                     attempt_id,
                     attempt_number,
                     ExecutionStatus::FAILED,
                     verification::VerificationOutcome::NOT_APPLICABLE,
                     LifecycleState::READY))
        {
             return fail("Runtime could not retain the confirmed-failure Attempt disposition event.", LifecycleState::READY);
        }

        return ConfirmedFailureRecoveryResult::RETRY_PREPARED;
    }

    // 6. Reject unknown decisions. Only RETRY_REJECTED is terminal.
    if (recovery_decision->decisionType() != recovery::RecoveryDecisionType::RETRY_REJECTED)
    {
        return fail("Recovery Policy returned an unrecognized decision during confirmed-failure recovery.");
    }

    // 7. Finalize the logical Operation as FAILED.
    LifecycleAuthorization failed_authorization{
        operation_id,
        LifecycleState::RECOVERING,
        LifecycleState::FAILED,
        OperationFailureKind::RECOVERY_NOT_PERMITTED,
        "Recovery Policy rejected retry after confirmed execution failure."
    };

    const auto failed_transition = invokeOperation([&]()
    {
        return operation->tryTransitionLifecycleState(failed_authorization);
    }, operation_id, attempt_id, failure_stage,
       LifecycleState::RECOVERING, ExecutionStatus::FAILED,
       "Lifecycle transition to FAILED threw during confirmed-failure recovery: ",
       verification::VerificationOutcome::NOT_APPLICABLE);

    if (!failed_transition.has_value())
    {
        return ConfirmedFailureRecoveryResult::COORDINATION_FAILURE;
    }

    if (*failed_transition != LifecycleTransitionResult::TRANSITIONED)
    {
        return fail("Runtime could not transition the Operation from RECOVERING to FAILED.");
    }

    // 8. Validate the terminal Operation state and failure context.
    const auto terminal_snapshot = invokeOperation([&]()
    {
        return operation->createSnapshot();
    }, operation_id, attempt_id, failure_stage,
       LifecycleState::FAILED, ExecutionStatus::FAILED,
       "Operation snapshot lookup threw after confirmed-failure terminalization: ",
       verification::VerificationOutcome::NOT_APPLICABLE);

    if (!terminal_snapshot.has_value())
    {
        return ConfirmedFailureRecoveryResult::COORDINATION_FAILURE;
    }

    if (terminal_snapshot->operation_id != operation_id ||
        terminal_snapshot->lifecycle_state != LifecycleState::FAILED ||
        !terminal_snapshot->failure_kind.has_value() ||
        *terminal_snapshot->failure_kind != OperationFailureKind::RECOVERY_NOT_PERMITTED ||
        !terminal_snapshot->failure_detail.has_value() ||
        terminal_snapshot->failure_detail->empty())
    {
        return fail(
            "Terminal Operation postcondition failed after Recovery Policy rejected retry.",
            LifecycleState::FAILED);
    }

     if (!retainAttemptDispositionEvent(
        operation,
        operation_id,
        attempt_id,
        attempt_number,
        ExecutionStatus::FAILED,
        verification::VerificationOutcome::NOT_APPLICABLE,
        LifecycleState::FAILED))
     {
        return fail("Runtime could not retain the terminal failed-Attempt disposition event.", LifecycleState::FAILED);
     }

    // The failed Attempt remains retained as FAILED / NOT_APPLICABLE.
    return ConfirmedFailureRecoveryResult::FAILED_FINALIZED;
};

    enum class MismatchRecoveryProcessingResult
    {
        FAILED_FINALIZED,
        RETRY_PREPARED,
        COORDINATION_FAILURE
    };

// Shared handling for a verification MISMATCH.
//
// Used by both normal execution and reconciliation-confirmed success.
// A mismatch does not change the confirmed execution status.
//
// Returns:
// - FAILED_FINALIZED when Recovery Policy rejects retry and the
//   Operation is safely finalized as FAILED.
// - RETRY_PREPARED when an approved retry Attempt has been created
//   and the Operation has transitioned to READY.
// - COORDINATION_FAILURE when a required validation or operation fails.

    auto processMismatchRecovery = [&](
         Operation* operation,
         const OperationId& operation_id,
         const AttemptId& attempt_id,
         std::uint32_t attempt_number,
         const execution::ExecutionResult& execution_result,
         bool reconciliation_target_expected) -> MismatchRecoveryProcessingResult
    {
        const CoordinationFailureStage failure_stage = CoordinationFailureStage::VERIFICATION_RESULT_LIFECYCLE_TRANSITION;

        if (operation == nullptr)
        {
            recordCoordinationFailure(
                operation_id, attempt_id, failure_stage,
                LifecycleState::VERIFYING, ExecutionStatus::SUCCEEDED,
                "Mismatch recovery received a null Operation.",
                verification::VerificationOutcome::MISMATCH);

            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        const auto retry_safety = assessRetrySafety(execution_result, execution::ExecutionOutcome::CONFIRMED_SUCCESS);

        if (!retry_safety.has_value() || execution_result.operationId() != operation_id || execution_result.attemptId() != attempt_id)
        {
            recordCoordinationFailure(
                       operation_id,
                       attempt_id,
                       failure_stage,
                       LifecycleState::VERIFYING,
                       ExecutionStatus::SUCCEEDED,
                       "Mismatch recovery could not validate the exact execution result or establish retry safety.",
                       verification::VerificationOutcome::MISMATCH);

              return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        // Validate Operation identity and lifecycle.

        const auto operation_identity = invokeOperation([&]()
        {
            return operation->getOperationId();
        }, operation_id, attempt_id, failure_stage,
           LifecycleState::VERIFYING, ExecutionStatus::SUCCEEDED,
           "Operation identity lookup failed during mismatch recovery: ",
           verification::VerificationOutcome::MISMATCH);

        if (!operation_identity.has_value())
        {
            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        if (*operation_identity != operation_id)
        {
            recordCoordinationFailure(
                operation_id, attempt_id, failure_stage,
                LifecycleState::VERIFYING, ExecutionStatus::SUCCEEDED,
                "Mismatch recovery found an Operation identity mismatch.",
                verification::VerificationOutcome::MISMATCH);

            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        const auto lifecycle = invokeOperation([&]()
        {
            return operation->getLifecycleState();
        }, operation_id, attempt_id, failure_stage,
           LifecycleState::VERIFYING, ExecutionStatus::SUCCEEDED,
           "Lifecycle lookup failed during mismatch recovery: ",
           verification::VerificationOutcome::MISMATCH);

        if (!lifecycle.has_value())
        {
            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        if (*lifecycle != LifecycleState::VERIFYING)
        {
            recordCoordinationFailure(
                operation_id, attempt_id, failure_stage,
                LifecycleState::VERIFYING, ExecutionStatus::SUCCEEDED,
                "Mismatch recovery requires the Operation to be in VERIFYING.",
                verification::VerificationOutcome::MISMATCH);

            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        // Validate the exact Attempt and retained MISMATCH.

        const auto attempt_result = invokeOperation([&]()
        {
            return operation->findAttempt(attempt_id);
        }, operation_id, attempt_id, failure_stage,
           LifecycleState::VERIFYING, ExecutionStatus::SUCCEEDED,
           "Attempt lookup failed during mismatch recovery: ",
           verification::VerificationOutcome::MISMATCH);

        if (!attempt_result.has_value())
        {
            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        if (!attempt_result->has_value())
        {
            recordCoordinationFailure(
                operation_id, attempt_id, failure_stage,
                LifecycleState::VERIFYING, std::nullopt,
                "Mismatch recovery could not find the exact Attempt.",
                verification::VerificationOutcome::MISMATCH);

            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        const ExecutionAttemptSnapshot& attempt_snapshot = **attempt_result;

        if (attempt_snapshot.operation_id != operation_id ||
            attempt_snapshot.attempt_id != attempt_id ||
            attempt_snapshot.attempt_number != attempt_number ||
            attempt_snapshot.status != ExecutionStatus::SUCCEEDED ||
            !attempt_snapshot.verification_outcome.has_value() ||
            *attempt_snapshot.verification_outcome !=
                verification::VerificationOutcome::MISMATCH)
        {
            recordCoordinationFailure(
                operation_id, attempt_id, failure_stage,
                LifecycleState::VERIFYING, attempt_snapshot.status,
                "Mismatch recovery found an inconsistent Attempt identity, status, or verification outcome.",
                attempt_snapshot.verification_outcome);

            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        // A reconciliation-triggered mismatch must still own the exact
        // retained reconciliation target before any lifecycle mutation.

        if (reconciliation_target_expected)
        {
            const auto record_iterator = operation_processing_records_.find(operation_id.getValue());

            if (record_iterator == operation_processing_records_.end() ||
                !record_iterator->second.reconciliation_attempt_id.has_value() ||
                *record_iterator->second.reconciliation_attempt_id != attempt_id)
            {
                recordCoordinationFailure(
                    operation_id, attempt_id, failure_stage,
                    LifecycleState::VERIFYING, ExecutionStatus::SUCCEEDED,
                    "Mismatch recovery could not validate the exact reconciliation target.",
                    verification::VerificationOutcome::MISMATCH);

                return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
            }
        }

        // Transition VERIFYING -> RECOVERING.
        //
        // The Attempt remains SUCCEEDED with verification outcome MISMATCH.

        LifecycleAuthorization recovering_authorization{
            operation_id,
            LifecycleState::VERIFYING,
            LifecycleState::RECOVERING };

        const auto recovering_transition = invokeOperation([&]()
        {
            return operation->tryTransitionLifecycleState(recovering_authorization);
        }, operation_id, attempt_id, failure_stage,
           LifecycleState::VERIFYING, ExecutionStatus::SUCCEEDED,
           "Lifecycle transition to RECOVERING threw during mismatch recovery: ",
           verification::VerificationOutcome::MISMATCH);

        if (!recovering_transition.has_value())
        {
            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        if (*recovering_transition != LifecycleTransitionResult::TRANSITIONED)
        {
            recordCoordinationFailure(
                operation_id, attempt_id, failure_stage,
                LifecycleState::VERIFYING, ExecutionStatus::SUCCEEDED,
                "Operation could not transition from VERIFYING to RECOVERING after MISMATCH.",
                verification::VerificationOutcome::MISMATCH);

            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        const auto recovering_state = invokeOperation([&]()
        {
            return operation->getLifecycleState();
        }, operation_id, attempt_id, failure_stage,
           LifecycleState::RECOVERING, ExecutionStatus::SUCCEEDED,
           "Lifecycle lookup failed after entering RECOVERING: ",
           verification::VerificationOutcome::MISMATCH);

        if (!recovering_state.has_value())
        {
            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        if (*recovering_state != LifecycleState::RECOVERING)
        {
            recordCoordinationFailure(
                operation_id, attempt_id, failure_stage,
                LifecycleState::RECOVERING, ExecutionStatus::SUCCEEDED,
                "Lifecycle postcondition failed after entering RECOVERING.",
                verification::VerificationOutcome::MISMATCH);

            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        //Evaluate the mismatch through Recovery Policy.

        const auto attempts_used = invokeOperation([&]()
        {
            return operation->getAttemptCount();
        }, operation_id, attempt_id, failure_stage,
           LifecycleState::RECOVERING, ExecutionStatus::SUCCEEDED,
           "Attempt count lookup failed during mismatch recovery: ",
           verification::VerificationOutcome::MISMATCH);

        if (!attempts_used.has_value())
        {
            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        if (*attempts_used == 0 || *attempts_used != static_cast<std::size_t>(attempt_number))
        {
            recordCoordinationFailure(
                operation_id, attempt_id, failure_stage,
                LifecycleState::RECOVERING, ExecutionStatus::SUCCEEDED,
                "Operation attempt count is inconsistent with the mismatched Attempt.",
                verification::VerificationOutcome::MISMATCH);

            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        std::optional<recovery::RecoveryDecision> recovery_decision;

        try
        {
            const recovery::RecoveryDecisionContext recovery_context{
                recovery::RecoveryFailureClass::OUTCOME_MISMATCH,
                *retry_safety,
                static_cast<std::uint32_t>(*attempts_used)};

            recovery_decision.emplace(recovery_policy_.evaluate(recovery_context));
        }
        catch (const std::exception& exception)
        {
            recordCoordinationFailure(
                operation_id, attempt_id, failure_stage,
                LifecycleState::RECOVERING, ExecutionStatus::SUCCEEDED,
                std::string("RecoveryPolicy::evaluate() threw during mismatch recovery: ") + exception.what(),
                verification::VerificationOutcome::MISMATCH);

            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }
        catch (...)
        {
            recordCoordinationFailure(
                operation_id, attempt_id, failure_stage,
                LifecycleState::RECOVERING, ExecutionStatus::SUCCEEDED,
                "RecoveryPolicy::evaluate() threw an unknown exception during mismatch recovery.",
                verification::VerificationOutcome::MISMATCH);

            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

         if (!recovery_decision.has_value())
         {
            recordCoordinationFailure(
                   operation_id,
                   attempt_id,
                   failure_stage,
                   LifecycleState::RECOVERING,
                   ExecutionStatus::SUCCEEDED,
                   "Recovery Policy returned no decision during mismatch recovery.",
                   verification::VerificationOutcome::MISMATCH
         );

             return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
         }

         if (recovery_decision->decisionType() == recovery::RecoveryDecisionType::RETRY_APPROVED)
         {
            const auto new_attempt_id = prepareApprovedRetry(
                    operation,
                    operation_id,
                    attempt_id,
                    attempt_number,
                    execution_result,
                    execution::ExecutionOutcome::CONFIRMED_SUCCESS,
                    *recovery_decision,
                    ExecutionStatus::SUCCEEDED,
                    verification::VerificationOutcome::MISMATCH,
                    failure_stage);

        if (!new_attempt_id.has_value())
        {
              return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        // Retire the previous reconciliation target only after
        // the new Attempt has been successfully prepared.
        if (reconciliation_target_expected)
        {
            const auto record_iterator = operation_processing_records_.find(operation_id.getValue());

            if (record_iterator == operation_processing_records_.end() ||
                !record_iterator->second.reconciliation_attempt_id.has_value() ||
                *record_iterator->second.reconciliation_attempt_id != attempt_id)
            {
                recordCoordinationFailure(
                     operation_id,
                     attempt_id,
                     failure_stage,
                     LifecycleState::READY,
                     ExecutionStatus::NOT_STARTED,
                     "Approved retry could not retire the exact previous reconciliation target.",
                     std::nullopt);

               return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
            }

            record_iterator->second.reconciliation_attempt_id.reset();
        }

        if (!retainApprovedRetryBarrier(
                   operation,
                   operation_id,
                   *new_attempt_id))
       {
           return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
       }

        if (!retainAttemptDispositionEvent(
                   operation,
                   operation_id,
                   attempt_id,
                   attempt_number,
                   ExecutionStatus::SUCCEEDED,
                   verification::VerificationOutcome::MISMATCH,
                   LifecycleState::READY))
       {
            recordCoordinationFailure(
                  operation_id,
                  attempt_id,
                  failure_stage,
                  LifecycleState::READY,
                  ExecutionStatus::SUCCEEDED,
                  "Runtime could not retain the mismatched Attempt disposition event.",
                   verification::VerificationOutcome::MISMATCH);

          return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
       }

       return MismatchRecoveryProcessingResult::RETRY_PREPARED;
      }

      if (recovery_decision->decisionType() != recovery::RecoveryDecisionType::RETRY_REJECTED)
      {
         recordCoordinationFailure(
               operation_id,
               attempt_id,
               failure_stage,
               LifecycleState::RECOVERING,
               ExecutionStatus::SUCCEEDED,
               "Recovery Policy returned an unrecognized decision during mismatch recovery.",
               verification::VerificationOutcome::MISMATCH);

         return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
      }


        // Finalize the Operation as FAILED.
        //
        // Do not change the Attempt's SUCCEEDED execution status.
        // Do not create another Attempt.

        LifecycleAuthorization failed_authorization{
            operation_id,
            LifecycleState::RECOVERING,
            LifecycleState::FAILED,
            OperationFailureKind::RECOVERY_NOT_PERMITTED,
            "Recovery Policy rejected retry after verification outcome MISMATCH."
        };

        const auto failed_transition = invokeOperation([&]()
        {
            return operation->tryTransitionLifecycleState(failed_authorization);
        }, operation_id, attempt_id, failure_stage,
           LifecycleState::RECOVERING, ExecutionStatus::SUCCEEDED,
           "Lifecycle transition to FAILED threw during mismatch recovery: ",
           verification::VerificationOutcome::MISMATCH);

        if (!failed_transition.has_value())
        {
            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        if (*failed_transition != LifecycleTransitionResult::TRANSITIONED)
        {
            recordCoordinationFailure(
                operation_id, attempt_id, failure_stage,
                LifecycleState::RECOVERING, ExecutionStatus::SUCCEEDED,
                "Operation could not transition from RECOVERING to FAILED after MISMATCH.",
                verification::VerificationOutcome::MISMATCH);

            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        //  Validate the terminal Operation and unchanged Attempt.

        const auto terminal_snapshot = invokeOperation([&]()
        {
            return operation->createSnapshot();
        }, operation_id, attempt_id, failure_stage,
           LifecycleState::FAILED, ExecutionStatus::SUCCEEDED,
           "Operation snapshot lookup failed after mismatch recovery: ",
           verification::VerificationOutcome::MISMATCH);

        if (!terminal_snapshot.has_value())
        {
            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        if (terminal_snapshot->operation_id != operation_id ||
            terminal_snapshot->lifecycle_state != LifecycleState::FAILED ||
            !terminal_snapshot->failure_kind.has_value() ||
            *terminal_snapshot->failure_kind != OperationFailureKind::RECOVERY_NOT_PERMITTED ||
            !terminal_snapshot->failure_detail.has_value() ||
            terminal_snapshot->failure_detail->empty())
        {
            recordCoordinationFailure(
                operation_id, attempt_id, failure_stage,
                LifecycleState::FAILED, ExecutionStatus::SUCCEEDED,
                "Terminal Operation postcondition failed after mismatch recovery.",
                verification::VerificationOutcome::MISMATCH);

            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        const auto terminal_attempt_result = invokeOperation([&]()
        {
            return operation->findAttempt(attempt_id);
        }, operation_id, attempt_id, failure_stage,
           LifecycleState::FAILED, ExecutionStatus::SUCCEEDED,
           "Terminal Attempt lookup failed after mismatch recovery: ",
           verification::VerificationOutcome::MISMATCH);

        if (!terminal_attempt_result.has_value())
        {
            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        if (!terminal_attempt_result->has_value())
        {
            recordCoordinationFailure(
                operation_id, attempt_id, failure_stage,
                LifecycleState::FAILED, ExecutionStatus::SUCCEEDED,
                "Terminal Attempt lookup returned no Attempt after mismatch recovery.",
                verification::VerificationOutcome::MISMATCH);

            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        const ExecutionAttemptSnapshot& terminal_attempt = **terminal_attempt_result;

        if (terminal_attempt.operation_id != operation_id ||
            terminal_attempt.attempt_id != attempt_id ||
            terminal_attempt.attempt_number != attempt_number ||
            terminal_attempt.status != ExecutionStatus::SUCCEEDED ||
            !terminal_attempt.verification_outcome.has_value() ||
            *terminal_attempt.verification_outcome != verification::VerificationOutcome::MISMATCH)
        {
            recordCoordinationFailure(
                operation_id, attempt_id, failure_stage,
                LifecycleState::FAILED, ExecutionStatus::SUCCEEDED,
                "Attempt postcondition failed: confirmed execution success or MISMATCH was not preserved.",
                verification::VerificationOutcome::MISMATCH);

            return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        //  Retire the reconciliation target when applicable.

        if (reconciliation_target_expected)
        {
            const auto record_iterator = operation_processing_records_.find(operation_id.getValue());

            if (record_iterator == operation_processing_records_.end() ||
                !record_iterator->second.reconciliation_attempt_id.has_value() ||
                *record_iterator->second.reconciliation_attempt_id != attempt_id)
            {
                recordCoordinationFailure(
                    operation_id, attempt_id, failure_stage,
                    LifecycleState::FAILED, ExecutionStatus::SUCCEEDED,
                    "Terminal mismatched Operation could not retire its exact reconciliation target.",
                    verification::VerificationOutcome::MISMATCH);

                return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
            }

            record_iterator->second.reconciliation_attempt_id.reset();
        }

        if (!retainAttemptDispositionEvent(
                    operation,
                    operation_id,
                    attempt_id,
                    attempt_number,
                    ExecutionStatus::SUCCEEDED,
                    verification::VerificationOutcome::MISMATCH,
                    LifecycleState::FAILED))
       {
              recordCoordinationFailure(
                     operation_id,
                     attempt_id,
                     failure_stage,
                     LifecycleState::FAILED,
                     ExecutionStatus::SUCCEEDED,
                     "Runtime could not retain the terminal mismatched-Attempt disposition event.",
                     verification::VerificationOutcome::MISMATCH);

              return MismatchRecoveryProcessingResult::COORDINATION_FAILURE;
        }

        return MismatchRecoveryProcessingResult::FAILED_FINALIZED;
    };

    // Step 1: Validate the consistency of the ordered barrier index
    // and the identity of every retained event.

    std::unordered_set<std::string> ordered_keys{};

    ordered_keys.reserve(pending_barrier_order_.size());

    for (const std::string& operation_key : pending_barrier_order_)
    {
        if (!ordered_keys.insert(operation_key).second)
        {
            recordBarrierInvariantFailure(
                OperationId{operation_key},
                std::nullopt,
                LifecycleState::READY,
                std::nullopt,
                "Duplicate OperationId exists in the pending barrier order.");

            return result;
        }

        const auto barrier_iterator = pending_pre_execution_barriers_.find(operation_key);

        if (barrier_iterator == pending_pre_execution_barriers_.end())
        {
            recordBarrierInvariantFailure(
                OperationId{operation_key},
                std::nullopt,
                LifecycleState::READY,
                std::nullopt,
                "Pending barrier order references a missing barrier.");

            return result;
        }

        const auto* event_payload = std::get_if<ExecutionAuthorizationIntentEvent>(&barrier_iterator->second.event.getData().payload);

        if (event_payload == nullptr)
        {
            recordBarrierInvariantFailure(
                OperationId{operation_key},
                std::nullopt,
                LifecycleState::READY,
                std::nullopt,
                "Pending barrier does not contain an ExecutionAuthorizationIntentEvent.");

            return result;
        }

        if (event_payload->operation_id.getValue() != operation_key)
        {
            recordBarrierInvariantFailure(
                event_payload->operation_id,
                event_payload->attempt_id,
                LifecycleState::READY,
                std::nullopt,
                "Pending barrier map key does not match the OperationId in its event.");

            return result;
        }
    }

    // Every map entry must also have exactly one ordered-index entry.
    for (const auto& [operation_key, barrier] : pending_pre_execution_barriers_)
    {
        if (ordered_keys.find(operation_key) == ordered_keys.end())
        {
            const auto* event_payload = std::get_if<ExecutionAuthorizationIntentEvent>(&barrier.event.getData().payload);

            if (event_payload != nullptr)
            {
                recordBarrierInvariantFailure(
                    event_payload->operation_id,
                    event_payload->attempt_id,
                    LifecycleState::READY,
                    std::nullopt,
                    "Pending barrier map contains an entry absent from the ordered index.");
            }
            else
            {
                recordBarrierInvariantFailure(
                    OperationId{operation_key},
                    std::nullopt,
                    LifecycleState::READY,
                    std::nullopt,
                    "Pending barrier map contains an unordered entry with an invalid event payload.");
            }

            return result;
        }
    }

    // Step 1.1: Validate the consistency of the retained
    // late-resolution warning map and ordered index.

    std::unordered_set<std::string> ordered_warning_keys{};

    ordered_warning_keys.reserve(pending_late_resolution_warning_order_.size());

    for (const std::string& warning_key : pending_late_resolution_warning_order_)
    {
        if (!ordered_warning_keys.insert(warning_key).second)
        {
            activateLoggerStateHold("Duplicate OperationId exists in the late-resolution warning order.");

            return result;
        }

        const auto warning_iterator = pending_late_resolution_warnings_.find(warning_key);

        if (warning_iterator == pending_late_resolution_warnings_.end())
        {
            activateLoggerStateHold("Late-resolution warning order references a missing warning.");

            return result;
        }

        const auto* warning_payload = std::get_if<LateResolutionWarningEvent>(&warning_iterator->second.event.getData().payload);

        if (warning_payload == nullptr)
        {
            activateLoggerStateHold("Retained late-resolution warning has an invalid event payload.");

            return result;
        }

        if (warning_payload->operation_id.getValue() != warning_key)
        {
            activateLoggerStateHold("Late-resolution warning map key does not match its event OperationId.");

            return result;
        }
    }

    // Every map entry must have exactly one corresponding
    // ordered-index entry.
    for (const auto& [warning_key, warning] : pending_late_resolution_warnings_)
    {
        if (std::count(pending_late_resolution_warning_order_.begin(), pending_late_resolution_warning_order_.end(), warning_key) != 1)
        {
            activateLoggerStateHold("Late-resolution warning map entry does not have exactly one ordered-index entry.");

            return result;
        }

        const auto* warning_payload = std::get_if<LateResolutionWarningEvent>(&warning.event.getData().payload);

        if (warning_payload == nullptr || warning_payload->operation_id.getValue() != warning_key)
        {
            activateLoggerStateHold("Late-resolution warning map contains an inconsistent event identity.");

            return result;
        }
    }

    // Step 1.2: Validate retained Attempt disposition-event integrity.

    std::unordered_set<std::string> disposition_event_ids{};

    disposition_event_ids.reserve(pending_attempt_disposition_events_.size());

    for (const auto& [disposition_key, disposition] :
         pending_attempt_disposition_events_)
    {
        const EventData& event_data = disposition.event.getData();

        const auto* payload =
            std::get_if<OperationAttemptDispositionEvent>(
                &event_data.payload
            );

        if (event_data.domain != EventDomain::EXECUTION ||
            event_data.source != EventSource::RUNTIME_CONTROLLER ||
            payload == nullptr)
        {
            activateLoggerStateHold(
                "Retained Attempt disposition event has an invalid "
                "domain, source, or payload."
            );

            return result;
        }

        std::string expected_key;
        std::string event_id;

        try
        {
            const std::string operation_value = payload->operation_id.getValue();

            const std::string attempt_value = payload->attempt_id.getValue();

            expected_key =
                std::to_string(operation_value.size()) + ":" +
                operation_value +
                attempt_value;

            event_id = disposition.event.getEventId().getValue();
        }
        catch (...)
        {
            activateLoggerStateHold(
                "Retained Attempt disposition event identity "
                "could not be validated."
            );

            return result;
        }

        if (disposition_key != expected_key ||
            payload->attempt_number == 0U ||
            event_id.empty())
        {
            activateLoggerStateHold(
                "Retained Attempt disposition event identity "
                "does not match its Runtime map entry."
            );

            return result;
        }

        if (!disposition_event_ids.insert(event_id).second)
        {
            activateLoggerStateHold(
                "Multiple Attempt disposition records contain "
                "the same EventId."
            );

            return result;
        }

        switch (disposition.state)
        {
            case AttemptDispositionEventState::SUBMISSION_REQUIRED:
            case AttemptDispositionEventState::APPEND_PENDING:
            case AttemptDispositionEventState::APPEND_CONFIRMED:
            case AttemptDispositionEventState::TERMINAL_FAILURE:
            case AttemptDispositionEventState::LOGGER_STATE_ERROR:
            {
                break;
            }

            default:
            {
                activateLoggerStateHold(
                    "Retained Attempt disposition event contains "
                    "an unrecognized Runtime state."
                );

                return result;
            }
        }
    }

    // Helper: translate Logger completion into barrier state.
    auto applyCompletionStatus = [](PendingPreExecutionBarrier& barrier, EventCompletionStatus completion_status)
    {
        switch (completion_status)
        {
            case EventCompletionStatus::APPENDED:
            {
                barrier.state = PreExecutionBarrierState::APPEND_CONFIRMED;
                break;
            }

            case EventCompletionStatus::PENDING:
            case EventCompletionStatus::OUTCOME_UNKNOWN:
            {
                barrier.state = PreExecutionBarrierState::APPEND_PENDING;
                break;
            }

            case EventCompletionStatus::NOT_FOUND:
            {
                barrier.state = PreExecutionBarrierState::LOGGER_STATE_ERROR;
                break;
            }

            case EventCompletionStatus::TERMINAL_FAILURE:
            {
                barrier.state = PreExecutionBarrierState::TERMINAL_FAILURE;
                break;
            }

            default:
            {
                barrier.state = PreExecutionBarrierState::LOGGER_STATE_ERROR;
                break;
            }
        }
    };

    // Step 2: Retry submissions in deterministic OperationId order.

    for (const std::string& operation_key : pending_barrier_order_)
    {
        PendingPreExecutionBarrier& barrier = pending_pre_execution_barriers_.at(operation_key);

        if (barrier.state != PreExecutionBarrierState::SUBMISSION_REQUIRED)
        {
            continue;
        }

        EventSubmissionResult submission_result{EventSubmissionStatus::SUBMISSION_FAILED};

        try
        {
            submission_result = event_logger_service_.submit(barrier.event);
        }
        catch (...)
        {
            // The Logger did not return a submission result.
            // Retain the same PendingEvent and retry it later.
            // Do not generate a replacement EventId.
            barrier.state = PreExecutionBarrierState::SUBMISSION_REQUIRED;

            return result;
        }

        const auto& event_payload = std::get<ExecutionAuthorizationIntentEvent>(barrier.event.getData().payload);

        result.submission_results.push_back(PreExecutionEventSubmissionResult{event_payload.operation_id, submission_result});

        switch (submission_result.status)
        {
            case EventSubmissionStatus::QUEUED:
            case EventSubmissionStatus::ALREADY_QUEUED:
            {
                barrier.state = PreExecutionBarrierState::APPEND_PENDING;

                break;
            }

            case EventSubmissionStatus::ALREADY_APPENDED:
            {
                EventCompletionStatus completion_status{EventCompletionStatus::NOT_FOUND};

                try
                {
                    completion_status = event_logger_service_.getCompletionStatus(barrier.event.getEventId());
                }
                catch (...)
                {
                    barrier.state = PreExecutionBarrierState::LOGGER_STATE_ERROR;

                    try
                    {
                        (void)activateRuntimeCoordinationHold("The Logger completion status could not be retrieved for the pre-execution authorization event.");
                    }
                    catch(...)
                    {
                         runtime_coordination_hold_active_ = true;
                    }

                    return result;
                }

                applyCompletionStatus(barrier, completion_status);

                if (barrier.state == PreExecutionBarrierState::LOGGER_STATE_ERROR)
                {
                   activateLoggerStateHold("The Logger returned an inconsistent completion status for an already-appended pre-execution event.");

                   return result;
                }

                break;
            }

            case EventSubmissionStatus::SUBMISSION_FAILED:
            {
                // The same PendingEvent must be submitted again.
                // Do not create a replacement EventId.
                barrier.state = PreExecutionBarrierState::SUBMISSION_REQUIRED;

                break;
            }

            case EventSubmissionStatus::INVALID_EVENT:
            case EventSubmissionStatus::EVENT_ID_CONFLICT:
            {
                barrier.state = PreExecutionBarrierState::TERMINAL_FAILURE;

                break;
            }

            default:
            {
                barrier.state = PreExecutionBarrierState::LOGGER_STATE_ERROR;

                activateLoggerStateHold("The Logger returned an unrecognized submission status while retrying a pre-execution event.");

                return result;
            }
        }
    }

    // Step 2.1: Retry retained late-resolution warning submissions.
    //
    // Always submit the exact PendingEvent retained by Runtime.
    // Never create a replacement EventId during a retry.

    for (const std::string& warning_key : pending_late_resolution_warning_order_)
    {
        PendingLateResolutionWarning& warning = pending_late_resolution_warnings_.at(warning_key);

        if (warning.state != LateResolutionWarningState::SUBMISSION_REQUIRED)
        {
            continue;
        }

        EventSubmissionResult submission_result{EventSubmissionStatus::SUBMISSION_FAILED};

        try
        {
            submission_result = event_logger_service_.submit(warning.event);
        }
        catch (...)
        {
            // The submission outcome is uncertain.
            // Retain and retry this exact PendingEvent later.
            warning.state = LateResolutionWarningState::SUBMISSION_REQUIRED;

            return result;
        }

        switch (submission_result.status)
        {
            case EventSubmissionStatus::QUEUED:
            case EventSubmissionStatus::ALREADY_QUEUED:
            {
                warning.state = LateResolutionWarningState::APPEND_PENDING;

                break;
            }

            case EventSubmissionStatus::SUBMISSION_FAILED:
            {
                // Temporary failure. Retry the same PendingEvent
                // during a later advancement.
                warning.state = LateResolutionWarningState::SUBMISSION_REQUIRED;

                break;
            }

            case EventSubmissionStatus::ALREADY_APPENDED:
            {
                EventCompletionStatus completion_status{EventCompletionStatus::NOT_FOUND};

                try
                {
                    completion_status = event_logger_service_.getCompletionStatus(warning.event.getEventId());
                }
                catch (...)
                {
                    warning.state = LateResolutionWarningState::LOGGER_STATE_ERROR;

                    activateLoggerStateHold("The Logger completion status could not be retrieved for an already-appended late-resolution warning.");

                    return result;
                }

                if (completion_status == EventCompletionStatus::APPENDED)
                {
                    warning.state = LateResolutionWarningState::APPEND_CONFIRMED;

                    break;
                }

                warning.state = LateResolutionWarningState::LOGGER_STATE_ERROR;

                activateLoggerStateHold("The Logger reported an inconsistent completion status for an already-appended late-resolution warning.");

                return result;
            }

            case EventSubmissionStatus::INVALID_EVENT:
            case EventSubmissionStatus::EVENT_ID_CONFLICT:
            {
                warning.state = LateResolutionWarningState::TERMINAL_FAILURE;

                activateLoggerStateHold("The Logger rejected a retained late-resolution warning or reported an EventId conflict.");

                return result;
            }

            default:
            {
                warning.state = LateResolutionWarningState::LOGGER_STATE_ERROR;

                activateLoggerStateHold("The Logger returned an unrecognized submission status for a late-resolution warning.");

                return result;
            }
        }
    }

    // Step 2.2: Submit retained Attempt disposition events.
    //
    // The map is ordered by its composite OperationId/AttemptId key,
    // giving deterministic traversal.
    //
    // Always submit the exact retained PendingEvent.
    // Never generate a replacement EventId for an uncertain submission.

    for (auto& disposition_entry : pending_attempt_disposition_events_)
    {
        PendingAttemptDispositionEvent& disposition = disposition_entry.second;

        if (disposition.state != AttemptDispositionEventState::SUBMISSION_REQUIRED)
        {
            continue;
        }

        EventSubmissionResult submission_result{EventSubmissionStatus::SUBMISSION_FAILED};

        try
        {
            submission_result = event_logger_service_.submit(disposition.event);
        }
        catch (...)
        {
            // The submission outcome is uncertain.
            // Preserve the exact PendingEvent and retry it later.
            disposition.state = AttemptDispositionEventState::SUBMISSION_REQUIRED;

            return result;
        }

        switch (submission_result.status)
        {
            case EventSubmissionStatus::QUEUED:
            case EventSubmissionStatus::ALREADY_QUEUED:
            {
                // Queue acceptance is not append confirmation.
                disposition.state = AttemptDispositionEventState::APPEND_PENDING;

                break;
            }

            case EventSubmissionStatus::SUBMISSION_FAILED:
            {
                // Retry the same retained PendingEvent later.
                disposition.state = AttemptDispositionEventState::SUBMISSION_REQUIRED;

                break;
            }

            case EventSubmissionStatus::ALREADY_APPENDED:
            {
                EventCompletionStatus completion_status{EventCompletionStatus::NOT_FOUND};

                try
                {
                    completion_status =
                        event_logger_service_.getCompletionStatus(
                            disposition.event.getEventId()
                        );
                }
                catch (...)
                {
                    disposition.state = AttemptDispositionEventState::LOGGER_STATE_ERROR;

                    activateLoggerStateHold(
                        "The Logger completion status could not be retrieved "
                        "for an already-appended Attempt disposition event."
                    );

                    return result;
                }

                if (completion_status == EventCompletionStatus::APPENDED)
                {
                    disposition.state = AttemptDispositionEventState::APPEND_CONFIRMED;

                    break;
                }

                disposition.state = AttemptDispositionEventState::LOGGER_STATE_ERROR;

                activateLoggerStateHold(
                    "The Logger reported an inconsistent completion status "
                    "for an already-appended Attempt disposition event."
                );

                return result;
            }

            case EventSubmissionStatus::INVALID_EVENT:
            case EventSubmissionStatus::EVENT_ID_CONFLICT:
            {
                disposition.state = AttemptDispositionEventState::TERMINAL_FAILURE;

                activateLoggerStateHold(
                    "The Logger rejected an Attempt disposition event "
                    "or reported an EventId conflict."
                );

                return result;
            }

            default:
            {
                disposition.state = AttemptDispositionEventState::LOGGER_STATE_ERROR;

                activateLoggerStateHold(
                    "The Logger returned an unrecognized submission status "
                    "for an Attempt disposition event."
                );

                return result;
            }
        }
    }


    // Step 3: Reconcile the Logger FIFO head first.

    try
    {
        result.reconciliation_result.emplace(event_logger_service_.reconcileHead());
    }
    catch (...)
    {
        // The Logger's FIFO head state is unknown.
        // Do not process another event or authorize execution.
        return result;
    }

    switch (result.reconciliation_result->status)
    {
        case EventReconciliationStatus::NO_PENDING_EVENT:
        case EventReconciliationStatus::HEAD_NOT_UNRESOLVED:
        {
            // No unresolved head requires reconciliation.
            // Process at most one FIFO event in this advancement.
            try
            {
                result.append_attempt_result.emplace(event_logger_service_.processNext(clock_.now()));
            }
            catch (...)
            {
                // The append attempt may have reached the Logger.
                // Its outcome is not established.
                // The next advancement must reconcile the FIFO head.
                return result;
            }

            break;
        }

        case EventReconciliationStatus::RECONCILED_APPENDED:
        case EventReconciliationStatus::REQUEUED:
        case EventReconciliationStatus::OUTCOME_UNKNOWN:
        case EventReconciliationStatus::EVENT_ID_CONFLICT:
        {
            // Do not attempt a fresh append in this call.
            break;
        }

        case EventReconciliationStatus::LOGGER_STATE_ERROR:
        {
            // Logger state is not reliable.
           // Stop before Registry resolution and execution dispatch.
            return result;
        }

        default:
        {
            // Unknown reconciliation result: fail closed.
            // Do not proceed to Registry resolution or execution dispatch.
            activateLoggerStateHold("The Logger returned an unrecognized event reconciliation status.");

            return result;
        }
    }

     // Step 3.1: Resolve Registry transactions after Logger advancement.
     //
     // RuntimeController owns Logger advancement and reconciliation.
     // Registry resolution only queries completion status and commits
     // Registry transitions after confirmed append.
    try
    {
        result.restriction_resolution_result.emplace(restriction_registry_.resolvePendingEventTransactions());
    }
    catch (...)
    {
        // Registry transaction state is not established.
        // Do not proceed to confirmed-barrier dispatch in this call.
        return result;
    }

    // Registry transaction resolution has already run. Confirm
    // committed cooldown records, retain pending transactions,
    // and retry only when the original transaction is no longer
    // pending and the original deadline has not expired.

    if (!advanceLateResolutionCooldowns(result.restriction_resolution_result.value()))
    {
        return result;
    }

    // A cooldown registration retry may have created a new
    // Registry transaction after the first resolution snapshot.
    // Refresh Registry transactions so the release validator
    // receives the current transaction state.
    if (!late_resolution_cooldowns_.empty())
    {
        try
        {
            result.restriction_resolution_result.emplace(restriction_registry_.resolvePendingEventTransactions());
        }
        catch (...)
        {
            // Registry transaction state is not established.
            // Do not proceed to hold release or execution dispatch.
            return result;
        }

        // Synchronize each retained cooldown record with the
        // refreshed Registry snapshot and authoritative records.
        if (!advanceLateResolutionCooldowns(result.restriction_resolution_result.value()))
        {
            return result;
        }
    }

    // Step 3.2: Refresh completion states for pending barriers.

    for (const std::string& operation_key : pending_barrier_order_)
    {
        PendingPreExecutionBarrier& barrier = pending_pre_execution_barriers_.at(operation_key);

        if (barrier.state != PreExecutionBarrierState::APPEND_PENDING && barrier.state != PreExecutionBarrierState::LOGGER_STATE_ERROR)
        {
            continue;
        }

        EventCompletionStatus completion_status{EventCompletionStatus::NOT_FOUND};

        try
        {
            completion_status = event_logger_service_.getCompletionStatus(barrier.event.getEventId());
        }
        catch (...)
        {
            barrier.state = PreExecutionBarrierState::LOGGER_STATE_ERROR;

            activateLoggerStateHold("The Logger completion status could not be retrieved while refreshing a pending pre-execution barrier.");

            return result;
        }

        applyCompletionStatus(barrier, completion_status);

        if (barrier.state == PreExecutionBarrierState::LOGGER_STATE_ERROR)
        {
           activateLoggerStateHold("The Logger returned an inconsistent completion status while refreshing a pending pre-execution barrier.");

           return result;
        }
    }

    // Step 3.3: Refresh completion states for pending
    // late-resolution warning events.

    for (const std::string& warning_key : pending_late_resolution_warning_order_)
    {
        PendingLateResolutionWarning& warning = pending_late_resolution_warnings_.at(warning_key);

        if (warning.state != LateResolutionWarningState::APPEND_PENDING)
        {
            continue;
        }

        EventCompletionStatus completion_status{EventCompletionStatus::NOT_FOUND};

        try
        {
            completion_status = event_logger_service_.getCompletionStatus(warning.event.getEventId());
        }
        catch (...)
        {
            warning.state = LateResolutionWarningState::LOGGER_STATE_ERROR;

            activateLoggerStateHold("The Logger completion status could not be retrieved while refreshing a pending late-resolution warning.");

            return result;
        }

        switch (completion_status)
        {
            case EventCompletionStatus::APPENDED:
            {
                warning.state = LateResolutionWarningState::APPEND_CONFIRMED;

                break;
            }

            case EventCompletionStatus::PENDING:
            case EventCompletionStatus::OUTCOME_UNKNOWN:
            {
                // The warning remains retained.
                // Its completion will be checked in a later advancement.
                warning.state = LateResolutionWarningState::APPEND_PENDING;

                break;
            }

            case EventCompletionStatus::NOT_FOUND:
            {
                warning.state = LateResolutionWarningState::LOGGER_STATE_ERROR;

                activateLoggerStateHold("The Logger could not find a retained late-resolution warning.");

                return result;
            }

            case EventCompletionStatus::TERMINAL_FAILURE:
            {
                warning.state = LateResolutionWarningState::TERMINAL_FAILURE;

                activateLoggerStateHold("The Logger reported terminal append failure for a late-resolution warning.");

                return result;
            }

            default:
            {
                warning.state = LateResolutionWarningState::LOGGER_STATE_ERROR;

                activateLoggerStateHold("The Logger returned an unrecognized completion status for a late-resolution warning.");

                return result;
            }
        }
    }

   // Step 3.4: Refresh completion states for retained
    // Attempt disposition events.
    //
    // APPEND_CONFIRMED records remain permanently retained
    // as deduplication evidence.
    //
    // Uncertain outcomes remain associated with the original
    // PendingEvent and EventId.

    for (auto& disposition_entry : pending_attempt_disposition_events_)
    {
        PendingAttemptDispositionEvent& disposition = disposition_entry.second;

        if (disposition.state != AttemptDispositionEventState::APPEND_PENDING)
        {
            continue;
        }

        EventCompletionStatus completion_status{
            EventCompletionStatus::NOT_FOUND
        };

        try
        {
            completion_status =
                event_logger_service_.getCompletionStatus(
                    disposition.event.getEventId()
                );
        }
        catch (...)
        {
            disposition.state = AttemptDispositionEventState::LOGGER_STATE_ERROR;

            activateLoggerStateHold(
                "The Logger completion status could not be retrieved "
                "while refreshing an Attempt disposition event."
            );

            return result;
        }

        switch (completion_status)
        {
            case EventCompletionStatus::APPENDED:
            {
                disposition.state = AttemptDispositionEventState::APPEND_CONFIRMED;

                break;
            }

            case EventCompletionStatus::PENDING:
            case EventCompletionStatus::OUTCOME_UNKNOWN:
            {
                // The exact event remains retained.
                // Its completion will be checked in a later advancement.
                disposition.state = AttemptDispositionEventState::APPEND_PENDING;

                break;
            }

            case EventCompletionStatus::NOT_FOUND:
            {
                disposition.state = AttemptDispositionEventState::LOGGER_STATE_ERROR;

                activateLoggerStateHold(
                    "The Logger could not find a retained Attempt "
                    "disposition event."
                );

                return result;
            }

            case EventCompletionStatus::TERMINAL_FAILURE:
            {
                disposition.state = AttemptDispositionEventState::TERMINAL_FAILURE;

                activateLoggerStateHold(
                    "The Logger reported terminal append failure "
                    "for an Attempt disposition event."
                );

                return result;
            }

            default:
            {
                disposition.state = AttemptDispositionEventState::LOGGER_STATE_ERROR;

                activateLoggerStateHold(
                    "The Logger returned an unrecognized completion status "
                    "for an Attempt disposition event."
                );

                return result;
            }
        }
    }


    // Step 3.5: Retire only warnings whose append has been
    // positively confirmed by the Event Logger.
    //
    // Warnings with uncertain or failed outcomes remain retained
    // for diagnosis and recovery.

    auto warning_order_iterator = pending_late_resolution_warning_order_.begin();

    while (warning_order_iterator != pending_late_resolution_warning_order_.end())
    {
        const std::string warning_key = *warning_order_iterator;

        auto warning_iterator = pending_late_resolution_warnings_.find(warning_key);

        if (warning_iterator == pending_late_resolution_warnings_.end())
        {
            activateLoggerStateHold("Late-resolution warning disappeared before confirmed retirement.");

            return result;
        }

        if (warning_iterator->second.state == LateResolutionWarningState::APPEND_CONFIRMED)
        {
            pending_late_resolution_warnings_.erase(warning_iterator);

            warning_order_iterator = pending_late_resolution_warning_order_.erase(warning_order_iterator);

            continue;
        }

        ++warning_order_iterator;
    }

    // Step 3.6: Propagate terminal pre-execution append failures
    // to their Operations before retiring the barriers.
    //
    // A terminal barrier must never remain attached to an Operation
    // in READY, and it must never be dispatched for execution.

    auto order_iterator = pending_barrier_order_.begin();

    std::vector<std::string> terminal_barriers_to_retire{};
    terminal_barriers_to_retire.reserve(pending_barrier_order_.size());

    while (order_iterator != pending_barrier_order_.end())
    {
        const std::string operation_key = *order_iterator;

        auto barrier_iterator = pending_pre_execution_barriers_.find(operation_key);

        if (barrier_iterator == pending_pre_execution_barriers_.end())
        {
            recordBarrierInvariantFailure(
                OperationId{operation_key},
                std::nullopt,
                LifecycleState::READY,
                std::nullopt,
                "Pending barrier order references a missing barrier during terminal failure processing.");

            return result;
        }

        PendingPreExecutionBarrier& barrier = barrier_iterator->second;

        if (barrier.state != PreExecutionBarrierState::TERMINAL_FAILURE)
        {
            ++order_iterator;
            continue;
        }

        const auto* event_payload = std::get_if<ExecutionAuthorizationIntentEvent>(&barrier.event.getData().payload);

        if (event_payload == nullptr)
        {
            recordBarrierInvariantFailure(
                OperationId{operation_key},
                std::nullopt,
                LifecycleState::READY,
                std::nullopt,
                "Terminal barrier contains an invalid event payload.");

            return result;
        }

        const OperationId operation_id = event_payload->operation_id;
        const AttemptId attempt_id = event_payload->attempt_id;
        const std::uint32_t attempt_number = event_payload->attempt_number;

        if (operation_id.getValue() != operation_key)
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                LifecycleState::READY,
                ExecutionStatus::NOT_STARTED,
                "Terminal barrier key does not match its OperationId.");

            return result;
        }

        // Retrieve the registered Operation.
        Operation* operation = nullptr;

        try
        {
            operation = operation_registry_.findOperation(operation_id);
        }
        catch (const std::exception& exception)
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                LifecycleState::READY,
                ExecutionStatus::NOT_STARTED,
                std::string("OperationRegistry lookup threw while processing a terminal barrier: ") + exception.what());

            return result;
        }
        catch (...)
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                LifecycleState::READY,
                ExecutionStatus::NOT_STARTED,
                "OperationRegistry lookup threw an unknown exception while processing a terminal barrier.");

            return result;
        }

        if (operation == nullptr)
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                LifecycleState::READY,
                ExecutionStatus::NOT_STARTED,
                "Terminal pre-execution barrier references an unregistered Operation.");

            return result;
        }

        // Confirm the registered Operation identity.

        const auto operation_identity_result = invokeOperation([&]()
        {
            return operation->getOperationId();
        }, operation_id, attempt_id,
           CoordinationFailureStage::BARRIER_INVARIANT_VALIDATION,
           LifecycleState::READY, ExecutionStatus::NOT_STARTED,
           "Operation::getOperationId() threw while processing a terminal barrier: ",
           std::nullopt);

        if (!operation_identity_result.has_value())
        {
            return result;
        }

        if (*operation_identity_result != operation_id)
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                LifecycleState::READY,
                ExecutionStatus::NOT_STARTED,
                "Registered Operation identity does not match its terminal barrier.");

            return result;
        }

        // Confirm the Operation lifecycle state.

        const auto lifecycle_state_result = invokeOperation([&]()
        {
            return operation->getLifecycleState();
        }, operation_id, attempt_id,
           CoordinationFailureStage::BARRIER_INVARIANT_VALIDATION,
           LifecycleState::READY, ExecutionStatus::NOT_STARTED,
           "Operation::getLifecycleState() threw while processing a terminal barrier: ",
           std::nullopt);

        if (!lifecycle_state_result.has_value())
        {
            return result;
        }

        const LifecycleState observed_lifecycle_state = *lifecycle_state_result;

        // Confirm exactly one attempt exists.

        const auto attempt_count_result = invokeOperation([&]()
        {
            return operation->getAttemptCount();
        }, operation_id, attempt_id,
           CoordinationFailureStage::BARRIER_INVARIANT_VALIDATION,
           observed_lifecycle_state, ExecutionStatus::NOT_STARTED,
           "Operation::getAttemptCount() threw while processing a terminal barrier: ",
           std::nullopt);

        if (!attempt_count_result.has_value())
        {
            return result;
        }

        const std::size_t attempt_count = static_cast<std::size_t>(*attempt_count_result);

        const bool attempt_count_valid = attempt_count > 0U && attempt_count <= static_cast<std::size_t>(
        std::numeric_limits<std::uint32_t>::max()) && attempt_count == static_cast<std::size_t>(attempt_number);

        if (!attempt_count_valid)
        {
           recordBarrierInvariantFailure(
                   operation_id,
                   attempt_id,
                   observed_lifecycle_state,
                   std::nullopt,
                  "Terminal pre-execution barrier does not match the "
                  "Operation's registered Attempt count.");

           return result;
       }

        // Independently retrieve and validate the initial attempt.

        const auto attempt_lookup_result = invokeOperation([&]()
        {
            return operation->findAttempt(attempt_id);
        }, operation_id, attempt_id,
           CoordinationFailureStage::BARRIER_INVARIANT_VALIDATION,
           observed_lifecycle_state, std::nullopt,
           "Operation::findAttempt() threw while processing a terminal barrier: ",
           std::nullopt);

        if (!attempt_lookup_result.has_value())
        {
            return result;
        }

        // The outer optional represents successful method invocation.
        // The inner optional represents whether the attempt exists.

        if (!attempt_lookup_result->has_value())
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                observed_lifecycle_state,
                std::nullopt,
                "Terminal pre-execution barrier references a missing attempt.");

            return result;
        }

        const ExecutionAttemptSnapshot& attempt_snapshot =
            **attempt_lookup_result;

        if (attempt_snapshot.operation_id != operation_id ||
            attempt_snapshot.attempt_id != attempt_id ||
            attempt_snapshot.attempt_number != attempt_number ||
            attempt_snapshot.status != ExecutionStatus::NOT_STARTED)
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                observed_lifecycle_state,
                attempt_snapshot.status,
                "Attempt does not match its terminal pre-execution barrier.");

            return result;
        }

        const std::string failure_detail =
            "PRE_EXECUTION_EVENT_APPEND_TERMINAL_FAILURE";

        // Apply the terminal Operation disposition.
        // READY -> FAILED is authorized only after all initial
        // Operation and attempt invariants have been confirmed.

        if (observed_lifecycle_state == LifecycleState::READY)
        {
            LifecycleAuthorization lifecycle_authorization{
                operation_id,
                LifecycleState::READY,
                LifecycleState::FAILED,
                OperationFailureKind::PRE_EXECUTION_EVENT_APPEND_FAILURE,
                failure_detail
            };

            const auto transition_result = invokeOperation([&]()
            {
                return operation->tryTransitionLifecycleState(lifecycle_authorization);
            }, operation_id, attempt_id,
               CoordinationFailureStage::BARRIER_INVARIANT_VALIDATION,
               LifecycleState::READY, ExecutionStatus::NOT_STARTED,
               "Operation::tryTransitionLifecycleState() threw while applying terminal pre-execution append failure: ",
               std::nullopt);

            if (!transition_result.has_value())
            {
                return result;
            }

            if (*transition_result != LifecycleTransitionResult::TRANSITIONED)
            {
                recordBarrierInvariantFailure(
                    operation_id,
                    attempt_id,
                    LifecycleState::READY,
                    ExecutionStatus::NOT_STARTED,
                    "Operation could not transition from READY to FAILED after terminal pre-execution append failure.");

                return result;
            }
        }
        else if (observed_lifecycle_state == LifecycleState::FAILED)
        {
            // Idempotent continuation: a previous advancement may
            // have completed the Operation transition but not retired
            // the corresponding barrier.

            if (!operation->getFailureKind().has_value() ||
                *operation->getFailureKind() != OperationFailureKind::PRE_EXECUTION_EVENT_APPEND_FAILURE ||
                !operation->getFailureDetail().has_value() ||
                *operation->getFailureDetail() != failure_detail)
            {
                recordBarrierInvariantFailure(
                    operation_id,
                    attempt_id,
                    LifecycleState::FAILED,
                    ExecutionStatus::NOT_STARTED,
                    "Operation is FAILED with a different failure context than its terminal barrier.");

                return result;
            }
        }
        else
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                observed_lifecycle_state,
                ExecutionStatus::NOT_STARTED,
                "Operation is neither READY nor consistently FAILED during terminal append failure processing.");

            return result;
        }

        // Confirm the terminal Operation disposition.

        const auto final_lifecycle_state_result = invokeOperation([&]()
        {
            return operation->getLifecycleState();
        }, operation_id, attempt_id,
           CoordinationFailureStage::BARRIER_INVARIANT_VALIDATION,
           LifecycleState::FAILED, ExecutionStatus::NOT_STARTED,
           "Operation::getLifecycleState() threw while confirming terminal append failure disposition: ",
           std::nullopt);

        if (!final_lifecycle_state_result.has_value())
        {
            return result;
        }

        if (*final_lifecycle_state_result != LifecycleState::FAILED ||
            !operation->getFailureKind().has_value() ||
            *operation->getFailureKind() != OperationFailureKind::PRE_EXECUTION_EVENT_APPEND_FAILURE ||
            !operation->getFailureDetail().has_value() ||
            *operation->getFailureDetail() != failure_detail)
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                LifecycleState::FAILED,
                ExecutionStatus::NOT_STARTED,
                "Operation failure disposition could not be confirmed after terminal pre-execution append failure.");

            return result;
        }

        // Confirm that the initial attempt was not advanced.

        const auto final_attempt_lookup_result = invokeOperation([&]()
        {
            return operation->findAttempt(attempt_id);
        }, operation_id, attempt_id,
           CoordinationFailureStage::BARRIER_INVARIANT_VALIDATION,
           LifecycleState::FAILED, std::nullopt,
           "Operation::findAttempt() threw while confirming the initial attempt after terminal append failure: ",
           std::nullopt);

        if (!final_attempt_lookup_result.has_value())
        {
            return result;
        }

        if (!final_attempt_lookup_result->has_value())
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                LifecycleState::FAILED,
                std::nullopt,
                "Initial attempt disappeared while processing terminal pre-execution append failure.");

            return result;
        }

        const ExecutionAttemptSnapshot& final_attempt_snapshot =
            **final_attempt_lookup_result;

        if (final_attempt_snapshot.operation_id != operation_id ||
            final_attempt_snapshot.attempt_id != attempt_id ||
            final_attempt_snapshot.attempt_number != attempt_number ||
            final_attempt_snapshot.status != ExecutionStatus::NOT_STARTED)
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                LifecycleState::FAILED,
                final_attempt_snapshot.status,
                "Initial attempt changed while processing terminal pre-execution append failure.");

            return result;
        }

        // Retire only after the Operation disposition and attempt
        // invariants have both been confirmed.
        terminal_barriers_to_retire.push_back(operation_key);

        ++order_iterator;
    }

    // Step 4: Capture an ordered snapshot before removing
    // barriers that are about to be handed off for execution.

    //result.barriers.reserve(pending_barrier_order_.size());

    std::vector<std::string> confirmed_operation_keys{};

    confirmed_operation_keys.reserve(pending_barrier_order_.size());

    for (const std::string& operation_key : pending_barrier_order_)
    {
        const PendingPreExecutionBarrier& barrier = pending_pre_execution_barriers_.at(operation_key);

        const auto& event_payload = std::get<ExecutionAuthorizationIntentEvent>(barrier.event.getData().payload);

        result.barriers.push_back(PreExecutionBarrierSnapshot{event_payload.operation_id, barrier.state});

        if (barrier.state == PreExecutionBarrierState::APPEND_CONFIRMED)
        {
            confirmed_operation_keys.push_back(operation_key);
        }
    }

    // Reserve result capacity before invoking any environment action.
    //result.execution_results.reserve(confirmed_operation_keys.size());

    // Retire terminal barriers only after their final states
    // have been included in the advancement result.

    // First pass: validate the entire retirement set.
    // No barrier is erased until every retirement candidate is valid.

    for (const std::string& operation_key : terminal_barriers_to_retire)
    {
        const auto barrier_iterator = pending_pre_execution_barriers_.find(operation_key);

        const auto order_iterator = std::find(pending_barrier_order_.begin(), pending_barrier_order_.end(), operation_key);

        if (barrier_iterator == pending_pre_execution_barriers_.end() ||
            order_iterator == pending_barrier_order_.end() ||
            barrier_iterator->second.state != PreExecutionBarrierState::TERMINAL_FAILURE)
        {
            recordBarrierInvariantFailure(
                OperationId{operation_key},
                std::nullopt,
                LifecycleState::FAILED,
                ExecutionStatus::NOT_STARTED,
                "Terminal barrier bookkeeping is inconsistent before retirement.");

            return result;
        }
    }

    // Second pass: all candidates have been validated.
    // V1 is single-process and sequential, so no concurrent mutation
    // can invalidate the just-completed validation pass.

    for (const std::string& operation_key : terminal_barriers_to_retire)
    {
        const auto barrier_iterator = pending_pre_execution_barriers_.find(operation_key);

        const auto order_iterator = std::find(pending_barrier_order_.begin(), pending_barrier_order_.end(), operation_key);

        pending_pre_execution_barriers_.erase(barrier_iterator);
        pending_barrier_order_.erase(order_iterator);
    }

     // Step 5: Select and query reconciliation candidates.
     //
     // std::map keeps this pass deterministic by OperationId. The unresolved-
     // operation hold blocks dispatch above, but deliberately does not block
     // this reconciliation pass.

     try
     {
         result.reconciliation_results.reserve(operation_processing_records_.size());
     }
     catch (...)
     {
         try
         {
             (void)activateRuntimeCoordinationHold("Runtime could not reserve storage for reconciliation results.");
         }
         catch (...)
         {
              runtime_coordination_hold_active_ = true;
         }

         return result;
     }

     for (auto& [operation_key, processing_record] : operation_processing_records_)
     {
          if (!processing_record.reconciliation_attempt_id.has_value() || processing_record.automatic_reconciliation_exhausted)
          {
              continue;
          }

          const OperationId reconciliation_operation_id{operation_key};

          const AttemptId reconciliation_attempt_id = *processing_record.reconciliation_attempt_id;

          Operation* reconciliation_operation = nullptr;

          try
          {
              reconciliation_operation = operation_registry_.findOperation(reconciliation_operation_id);
          }
          catch (const std::exception& exception)
          {
                recordCoordinationFailure(
                       reconciliation_operation_id,
                       reconciliation_attempt_id,
                       CoordinationFailureStage::RECONCILIATION_CANDIDATE_VALIDATION,
                       LifecycleState::RECONCILING,
                       std::nullopt,
                       std::string("OperationRegistry lookup failed during reconciliation candidate selection: ") + exception.what());

                return result;
          }
          catch (...)
          {
                recordCoordinationFailure(
                        reconciliation_operation_id,
                        reconciliation_attempt_id,
                        CoordinationFailureStage::RECONCILIATION_CANDIDATE_VALIDATION,
                        LifecycleState::RECONCILING,
                        std::nullopt,
                        "OperationRegistry lookup threw an unknown exception during reconciliation candidate selection.");

               return result;
          }

          if (reconciliation_operation == nullptr)
          {
                recordCoordinationFailure(
                         reconciliation_operation_id,
                         reconciliation_attempt_id,
                         CoordinationFailureStage::RECONCILIATION_CANDIDATE_VALIDATION,
                         LifecycleState::RECONCILING,
                         std::nullopt,
                         "Reconciliation candidate references an Operation that is not registered.");

                return result;
          }

          const auto registered_operation_id_result = invokeOperation([&]()
          {
               return reconciliation_operation->getOperationId();
          }, reconciliation_operation_id, reconciliation_attempt_id,
             CoordinationFailureStage::RECONCILIATION_CANDIDATE_VALIDATION,
             LifecycleState::RECONCILING, std::nullopt,
             "Operation::getOperationId() threw during reconciliation candidate validation: ",
             std::nullopt);

          if (!registered_operation_id_result.has_value())
          {
             return result;
          }

          if (*registered_operation_id_result != reconciliation_operation_id)
          {
              recordCoordinationFailure(
                           reconciliation_operation_id,
                           reconciliation_attempt_id,
                           CoordinationFailureStage::RECONCILIATION_CANDIDATE_VALIDATION,
                           LifecycleState::RECONCILING,
                           std::nullopt,
                           "Reconciliation candidate OperationId does not match the registered Operation identity.");

             return result;
          }

          const auto candidate_lifecycle_result = invokeOperation([&]()
          {
             return reconciliation_operation->getLifecycleState();
          }, reconciliation_operation_id, reconciliation_attempt_id,
             CoordinationFailureStage::RECONCILIATION_CANDIDATE_VALIDATION,
             LifecycleState::RECONCILING, std::nullopt,
             "Operation::getLifecycleState() threw during reconciliation candidate validation: ",
             std::nullopt);

             if (!candidate_lifecycle_result.has_value())
             {
                return result;
             }

          const auto candidate_attempt_result = invokeOperation([&]()
          {
                return reconciliation_operation->findAttempt(reconciliation_attempt_id);
          }, reconciliation_operation_id, reconciliation_attempt_id,
             CoordinationFailureStage::RECONCILIATION_CANDIDATE_VALIDATION,
             *candidate_lifecycle_result, std::nullopt,
             "Operation::findAttempt() threw during reconciliation candidate validation: ",
             std::nullopt);

          if (!candidate_attempt_result.has_value())
          {
             return result;
          }

          if (!candidate_attempt_result->has_value())
          {
             recordCoordinationFailure(
             reconciliation_operation_id,
             reconciliation_attempt_id,
             CoordinationFailureStage::RECONCILIATION_CANDIDATE_VALIDATION,
             *candidate_lifecycle_result ,
             std::nullopt,
             "Reconciliation candidate references an AttemptId absent from the Operation.");

             return result;
          }

          const ExecutionAttemptSnapshot& candidate_attempt = **candidate_attempt_result;

          if (candidate_attempt.operation_id != reconciliation_operation_id || candidate_attempt.attempt_id != reconciliation_attempt_id)
          {
             recordCoordinationFailure(
             reconciliation_operation_id,
             reconciliation_attempt_id,
             CoordinationFailureStage::RECONCILIATION_CANDIDATE_VALIDATION,
            *candidate_lifecycle_result,
             candidate_attempt.status,
             "Reconciliation candidate AttemptId or OperationId does not match the requested identity.",
             candidate_attempt.verification_outcome);

            return result;
           }

           const bool execution_reconciliation_candidate = *candidate_lifecycle_result == LifecycleState::RECONCILING &&
           (candidate_attempt.status == ExecutionStatus::PENDING || candidate_attempt.status == ExecutionStatus::UNKNOWN);

            const bool verification_reconciliation_candidate = *candidate_lifecycle_result == LifecycleState::RECONCILING &&
            candidate_attempt.status == ExecutionStatus::SUCCEEDED && candidate_attempt.verification_outcome.has_value() &&
            (*candidate_attempt.verification_outcome == verification::VerificationOutcome::UNABLE_TO_VERIFY ||
            *candidate_attempt.verification_outcome == verification::VerificationOutcome::ERROR);

           if (!execution_reconciliation_candidate && !verification_reconciliation_candidate)
           {
               recordCoordinationFailure(
               reconciliation_operation_id,
               reconciliation_attempt_id,
               CoordinationFailureStage::RECONCILIATION_CANDIDATE_VALIDATION,
               *candidate_lifecycle_result,
               candidate_attempt.status,
               "Reconciliation candidate lifecycle, execution status, and verification outcome are inconsistent.",
                candidate_attempt.verification_outcome);

                return result;
           }

           const recovery::ReconciliationContext reconciliation_context{
                 reconciliation_operation_id,
                 reconciliation_attempt_id,
                 processing_record.reconciliation_queries_performed,
                 processing_record.processing_started_at};

           std::optional<recovery::ReconciliationResult> reconciliation_result;

           try
           {
                 reconciliation_result.emplace(reconciliation_coordinator_.reconcile(reconciliation_context));
           }
           catch (const std::exception& exception)
           {
                 recordCoordinationFailure(
                         reconciliation_operation_id,
                         reconciliation_attempt_id,
                         CoordinationFailureStage::RECONCILIATION_QUERY_INVOCATION,
                         *candidate_lifecycle_result,
                         candidate_attempt.status,
                         std::string("ReconciliationCoordinator::reconcile() threw: ") + exception.what(),
                         candidate_attempt.verification_outcome);

                 return result;
           }
           catch (...)
           {
                  recordCoordinationFailure(
                         reconciliation_operation_id,
                         reconciliation_attempt_id,
                         CoordinationFailureStage::RECONCILIATION_QUERY_INVOCATION,
                         *candidate_lifecycle_result,
                         candidate_attempt.status,
                         "ReconciliationCoordinator::reconcile() threw an unknown exception.",
                         candidate_attempt.verification_outcome);

                  return result;
           }

           if (reconciliation_result->queryPerformed())
           {
               ++processing_record.reconciliation_queries_performed;
           }

           const recovery::ReconciliationDisposition disposition = reconciliation_result->disposition();

           const bool query_performed = reconciliation_result->queryPerformed();

           try
           {
               result.reconciliation_results.emplace_back(reconciliation_operation_id, reconciliation_attempt_id, std::move(*reconciliation_result));
           }
           catch (const std::exception& exception)
           {
                    recordCoordinationFailure(
                           reconciliation_operation_id,
                           reconciliation_attempt_id,
                           CoordinationFailureStage::RECONCILIATION_RESULT_RETENTION,
                           *candidate_lifecycle_result,
                           candidate_attempt.status,
                           std::string("Runtime could not retain reconciliation disposition ") +
                           std::to_string(static_cast<int>(disposition)) +
                           (query_performed ? " after performing the query: " : " without performing the query: ") + exception.what(),
                           candidate_attempt.verification_outcome);

                     return result;
            }
            catch (...)
            {
                     recordCoordinationFailure(
                            reconciliation_operation_id,
                            reconciliation_attempt_id,
                            CoordinationFailureStage::RECONCILIATION_RESULT_RETENTION,
                            *candidate_lifecycle_result,
                            candidate_attempt.status,
                            "Runtime could not retain a reconciliation result after coordinator invocation.",
                            candidate_attempt.verification_outcome);

                      return result;
             }

     }

    // Step 5.1: Validate and classify retained reconciliation results.
    //
    // No Operation state is changed in this phase.
    // Authoritative state updates belong to A6.
    // Reconciliation exhaustion belongs to A7.

    auto isRecognizedExecutionOutcome = [](execution::ExecutionOutcome outcome) -> bool
    {
        switch (outcome)
        {
            case execution::ExecutionOutcome::CONFIRMED_SUCCESS:
            case execution::ExecutionOutcome::CONFIRMED_FAILURE:
            case execution::ExecutionOutcome::PENDING:
            case execution::ExecutionOutcome::UNKNOWN:
                return true;

            default:
                return false;
        }
    };

    for (const ReconciliationAttemptResult& retained_reconciliation : result.reconciliation_results)
    {
        const recovery::ReconciliationResult& reconciliation = retained_reconciliation.reconciliation_result;

        const recovery::ReconciliationDisposition disposition = reconciliation.disposition();

        const auto& execution_result = reconciliation.executionResult();

        const bool query_performed = reconciliation.queryPerformed();
        const bool has_execution_result = execution_result.has_value();

        const bool identity_matches = has_execution_result &&
            execution_result->operationId() == retained_reconciliation.operation_id &&
            execution_result->attemptId() == retained_reconciliation.attempt_id;

        const bool recognized_execution_outcome = has_execution_result &&
            isRecognizedExecutionOutcome(execution_result->outcome());

        bool valid_result_contract = false;
        std::string validation_error;

        switch (disposition)
        {
            case recovery::ReconciliationDisposition::CONFIRMED_SUCCESS:
            {
                valid_result_contract =
                    query_performed &&
                    has_execution_result &&
                    identity_matches &&
                    execution_result->outcome() == execution::ExecutionOutcome::CONFIRMED_SUCCESS;

                validation_error = "CONFIRMED_SUCCESS requires a performed query and an identity-matching success result.";
                break;
            }
            case recovery::ReconciliationDisposition::CONFIRMED_FAILURE:
            {
                valid_result_contract =
                    query_performed &&
                    has_execution_result &&
                    identity_matches &&
                    execution_result->outcome() == execution::ExecutionOutcome::CONFIRMED_FAILURE;

                validation_error = "CONFIRMED_FAILURE requires a performed query and an identity-matching failure result.";
                break;
            }

            case recovery::ReconciliationDisposition::PENDING:
            {
                valid_result_contract =
                    query_performed &&
                    has_execution_result &&
                    identity_matches &&
                    execution_result->outcome() == execution::ExecutionOutcome::PENDING;

                validation_error = "PENDING requires a performed query and an identity-matching PENDING result.";
                break;
            }

            case recovery::ReconciliationDisposition::UNKNOWN:
            {
                valid_result_contract =
                    query_performed &&
                    has_execution_result &&
                    identity_matches &&
                    execution_result->outcome() == execution::ExecutionOutcome::UNKNOWN;

                validation_error = "UNKNOWN requires a performed query and an identity-matching UNKNOWN result.";
                break;
            }

            case recovery::ReconciliationDisposition::NO_RECORDED_RESULT:
            {
                valid_result_contract = query_performed && !has_execution_result;

                validation_error = "NO_RECORDED_RESULT requires a performed query and no returned execution result.";
                break;
            }

            case recovery::ReconciliationDisposition::QUERY_ERROR:
            {
                valid_result_contract = query_performed && !has_execution_result;

                validation_error = "QUERY_ERROR requires a performed query and no returned execution result.";
                break;
            }

            case recovery::ReconciliationDisposition::QUERY_LIMIT_EXHAUSTED:
            {
                valid_result_contract = !query_performed && !has_execution_result;

                validation_error = "QUERY_LIMIT_EXHAUSTED must not contain a query result or claim that a query was performed.";
                break;
            }

            case recovery::ReconciliationDisposition::PROCESSING_DURATION_EXHAUSTED:
            {
                valid_result_contract = !query_performed && !has_execution_result;

                validation_error = "PROCESSING_DURATION_EXHAUSTED must not contain a query result or claim that a query was performed.";
                break;
            }

            case recovery::ReconciliationDisposition::INVALID_RESULT_IDENTITY:
            {
                valid_result_contract =
                    query_performed &&
                    has_execution_result &&
                    !identity_matches;

                validation_error = "INVALID_RESULT_IDENTITY requires a performed query and a result with mismatched identity.";
                break;
            }

            case recovery::ReconciliationDisposition::INVALID_CONTEXT:
            {
                valid_result_contract = !query_performed && !has_execution_result;

                validation_error = "INVALID_CONTEXT must not contain a query result or claim that a query was performed.";
                break;
            }

            case recovery::ReconciliationDisposition::INVALID_EXECUTION_RESULT:
            {
                valid_result_contract =
                    query_performed &&
                    has_execution_result &&
                    identity_matches &&
                    !recognized_execution_outcome;

                validation_error = "INVALID_EXECUTION_RESULT requires a performed query, matching identity, and an unrecognized execution outcome.";
                break;
            }

            case recovery::ReconciliationDisposition::CONFIGURATION_ERROR:
            {
                valid_result_contract =
                    query_performed &&
                    !has_execution_result;

                validation_error = "CONFIGURATION_ERROR requires a performed query and no returned execution result.";
                break;
            }

            default:
            {
                validation_error = "ReconciliationCoordinator returned an unrecognized disposition.";
                break;
            }
        }

        if (!valid_result_contract)
        {
            recordCoordinationFailure(
                retained_reconciliation.operation_id,
                retained_reconciliation.attempt_id,
                CoordinationFailureStage::RECONCILIATION_RESULT_VALIDATION,
                LifecycleState::RECONCILING,
                std::nullopt,
                "Reconciliation result contract validation failed: " + validation_error);

            return result;
        }

        // disposition handling.
        // add their state-processing logic to the
        // corresponding authoritative and exhaustion cases.

        switch (disposition)
        {

            case recovery::ReconciliationDisposition::CONFIRMED_SUCCESS:
            {
                //Retrieve the authoritative execution evidence.

                if (!execution_result.has_value())
                {
                    recordCoordinationFailure(
                        retained_reconciliation.operation_id,
                        retained_reconciliation.attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        std::nullopt,
                        "CONFIRMED_SUCCESS disposition has no retained ExecutionResult.");

                    return result;
                }

                const execution::ExecutionResult& confirmed_execution_result = *execution_result;

                const OperationId& operation_id = retained_reconciliation.operation_id;

                const AttemptId& attempt_id = retained_reconciliation.attempt_id;

                //Re-fetch the registered Operation.

                Operation* operation = nullptr;

                try
                {
                    operation = operation_registry_.findOperation(operation_id);
                }
                catch (const std::exception& exception)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        std::nullopt,
                        std::string("OperationRegistry lookup failed while processing CONFIRMED_SUCCESS: ") +
                            exception.what());

                    return result;
                }
                catch (...)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        std::nullopt,
                        "OperationRegistry lookup threw an unknown exception while processing CONFIRMED_SUCCESS.");

                    return result;
                }

                if (operation == nullptr)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        std::nullopt,
                        "CONFIRMED_SUCCESS references an Operation that is no longer registered.");

                    return result;
                }

                //Validate the registered Operation identity.

                const auto operation_identity_result = invokeOperation([&]()
                {
                    return operation->getOperationId();
                }, operation_id, attempt_id,
                   CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                   LifecycleState::RECONCILING,
                   std::nullopt,
                   "Operation::getOperationId() threw while validating CONFIRMED_SUCCESS: ",
                   std::nullopt);

                if (!operation_identity_result.has_value())
                {
                    return result;
                }

                if (*operation_identity_result != operation_id)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        std::nullopt,
                        "CONFIRMED_SUCCESS Operation identity does not match the registered Operation.");

                    return result;
                }

                //Validate the current lifecycle state.

                const auto lifecycle_result = invokeOperation([&]()
                {
                    return operation->getLifecycleState();
                }, operation_id, attempt_id,
                   CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                   LifecycleState::RECONCILING,
                   std::nullopt,
                   "Operation::getLifecycleState() threw while validating CONFIRMED_SUCCESS: ",
                   std::nullopt);

                if (!lifecycle_result.has_value())
                {
                    return result;
                }

                if (*lifecycle_result != LifecycleState::RECONCILING)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        std::nullopt,
                        "CONFIRMED_SUCCESS requires the Operation to be in RECONCILING.");

                    return result;
                }

                //  Retrieve and validate the exact Attempt.

                const auto attempt_result = invokeOperation([&]()
                {
                    return operation->findAttempt(attempt_id);
                }, operation_id, attempt_id,
                   CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                   LifecycleState::RECONCILING,
                   std::nullopt,
                   "Operation::findAttempt() threw while validating CONFIRMED_SUCCESS: ",
                   std::nullopt);

                if (!attempt_result.has_value())
                {
                    return result;
                }

                if (!attempt_result->has_value())
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        std::nullopt,
                        "CONFIRMED_SUCCESS references an AttemptId absent from the Operation.");

                    return result;
                }

                const ExecutionAttemptSnapshot& candidate_attempt = **attempt_result;

                if (candidate_attempt.operation_id != operation_id ||
                    candidate_attempt.attempt_id != attempt_id ||
                    candidate_attempt.attempt_number == 0)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        candidate_attempt.status,
                        "CONFIRMED_SUCCESS Attempt identity or attempt number is invalid.",
                        candidate_attempt.verification_outcome);

                    return result;
                }

                //Determine which reconciliation path applies.

                const bool execution_candidate =
                    (candidate_attempt.status == ExecutionStatus::PENDING ||
                     candidate_attempt.status == ExecutionStatus::UNKNOWN) &&
                    !candidate_attempt.verification_outcome.has_value();

                const bool verification_candidate =
                    candidate_attempt.status == ExecutionStatus::SUCCEEDED &&
                    candidate_attempt.verification_outcome.has_value() &&
                    (*candidate_attempt.verification_outcome ==
                         verification::VerificationOutcome::UNABLE_TO_VERIFY ||
                     *candidate_attempt.verification_outcome ==
                         verification::VerificationOutcome::ERROR);

                if (!execution_candidate && !verification_candidate)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        candidate_attempt.status,
                        "CONFIRMED_SUCCESS does not match a valid execution or verification reconciliation candidate.",
                        candidate_attempt.verification_outcome);

                    return result;
                }

                const std::uint32_t attempt_number = candidate_attempt.attempt_number;

                const std::optional<verification::VerificationOutcome>previous_verification_outcome = candidate_attempt.verification_outcome;

                //For an execution candidate, retain SUCCEEDED.
                //
                // A verification candidate is already SUCCEEDED. Its
                // execution status must not be modified.

                if (execution_candidate)
                {
                    AttemptStatusUpdateAuthorization attempt_authorization{
                        operation_id,
                        attempt_id,
                        candidate_attempt.status,
                        ExecutionStatus::SUCCEEDED
                    };

                    const auto attempt_update_result = invokeOperation([&]()
                    {
                        return operation->tryUpdateAttemptStatus(
                            attempt_authorization);
                    }, operation_id, attempt_id,
                       CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                       LifecycleState::RECONCILING,
                       candidate_attempt.status,
                       "Operation::tryUpdateAttemptStatus() threw while retaining reconciliation-confirmed success: ",
                       std::nullopt);

                    if (!attempt_update_result.has_value())
                    {
                        return result;
                    }

                    if (*attempt_update_result != AttemptUpdateResult::UPDATED)
                    {
                        recordCoordinationFailure(
                            operation_id,
                            attempt_id,
                            CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                            LifecycleState::RECONCILING,
                            candidate_attempt.status,
                            "Runtime could not update the reconciled execution attempt to SUCCEEDED.");

                        return result;
                    }
                }

                //Validate the retained SUCCEEDED status.

                const auto updated_attempt_result = invokeOperation([&]()
                {
                    return operation->findAttempt(attempt_id);
                }, operation_id, attempt_id,
                   CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                   LifecycleState::RECONCILING,
                   ExecutionStatus::SUCCEEDED,
                   "Operation::findAttempt() threw while validating reconciliation-confirmed success: ",
                   previous_verification_outcome);

                if (!updated_attempt_result.has_value())
                {
                    return result;
                }

                if (!updated_attempt_result->has_value())
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        std::nullopt,
                        "Attempt disappeared after reconciliation-confirmed success was processed.",
                        previous_verification_outcome);

                    return result;
                }

                const ExecutionAttemptSnapshot& updated_attempt = **updated_attempt_result;

                if (updated_attempt.operation_id != operation_id ||
                    updated_attempt.attempt_id != attempt_id ||
                    updated_attempt.attempt_number != attempt_number ||
                    updated_attempt.status != ExecutionStatus::SUCCEEDED ||
                    updated_attempt.verification_outcome != previous_verification_outcome)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        updated_attempt.status,
                        "Reconciliation-confirmed success failed its Attempt postcondition validation.",
                        updated_attempt.verification_outcome);

                    return result;
                }

                //Transition RECONCILING -> VERIFYING.

                LifecycleAuthorization verifying_authorization{
                    operation_id,
                    LifecycleState::RECONCILING,
                    LifecycleState::VERIFYING
                };

                const auto lifecycle_update_result = invokeOperation([&]()
                {
                    return operation->tryTransitionLifecycleState(
                        verifying_authorization);
                }, operation_id, attempt_id,
                   CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                   LifecycleState::RECONCILING,
                   ExecutionStatus::SUCCEEDED,
                   "Operation::tryTransitionLifecycleState() threw while entering VERIFYING after reconciliation: ",
                   previous_verification_outcome);

                if (!lifecycle_update_result.has_value())
                {
                    return result;
                }

                if (*lifecycle_update_result != LifecycleTransitionResult::TRANSITIONED)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        ExecutionStatus::SUCCEEDED,
                        "Operation failed to transition from RECONCILING to VERIFYING after confirmed success.",
                        previous_verification_outcome);

                    return result;
                }

                // Validate the VERIFYING lifecycle postcondition.

                const auto resulting_lifecycle_result = invokeOperation([&]()
                {
                    return operation->getLifecycleState();
                }, operation_id, attempt_id,
                   CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                   LifecycleState::VERIFYING,
                   ExecutionStatus::SUCCEEDED,
                   "Operation::getLifecycleState() threw while validating VERIFYING after reconciliation: ",
                   previous_verification_outcome);

                if (!resulting_lifecycle_result.has_value())
                {
                    return result;
                }

                if (*resulting_lifecycle_result != LifecycleState::VERIFYING)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::VERIFYING,
                        ExecutionStatus::SUCCEEDED,
                        "Lifecycle postcondition failed: Operation did not retain VERIFYING after reconciliation.",
                        previous_verification_outcome);

                    return result;
                }

                // Invoke the shared verification processor.
                //
                // For execution candidates, the previous verification
                // outcome is empty.
                //
                // For verification candidates, the existing
                // UNABLE_TO_VERIFY or ERROR value is the expected
                // previous value for the verifier update.

                const auto verification_outcome =
                    processConfirmedSuccessVerification(
                        operation,
                        operation_id,
                        attempt_id,
                        attempt_number,
                        confirmed_execution_result,
                        previous_verification_outcome);

                if (!verification_outcome.has_value())
                {
                    return result;
                }

                // Retire the reconciliation target only
                // when verification has definitively completed.
                //
                // UNABLE_TO_VERIFY and ERROR retain their target inside
                // the shared verification processor.

                if (*verification_outcome == verification::VerificationOutcome::MISMATCH)
                {
                     const auto mismatch_result = processMismatchRecovery(
                                       operation,
                                       operation_id,
                                       attempt_id,
                                       attempt_number,
                                       *execution_result,
                                       true);

                     if (mismatch_result == MismatchRecoveryProcessingResult::COORDINATION_FAILURE)
                     {
                       return result;
                     }
                }

                if (*verification_outcome == verification::VerificationOutcome::MATCH)
                {
                    const auto processing_record_iterator = operation_processing_records_.find(operation_id.getValue());

                    if (processing_record_iterator == operation_processing_records_.end() ||
                        !processing_record_iterator->second.reconciliation_attempt_id.has_value() ||
                        *processing_record_iterator->second.reconciliation_attempt_id != attempt_id)
                    {
                        recordCoordinationFailure(
                            operation_id,
                            attempt_id,
                            CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                            LifecycleState::COMPLETED,
                            ExecutionStatus::SUCCEEDED,
                            "Completed reconciliation target could not be validated in the Operation processing records.",
                            verification::VerificationOutcome::MATCH);

                        return result;
                    }

                    processing_record_iterator->second.reconciliation_attempt_id.reset();
                }

                break;
            }


            case recovery::ReconciliationDisposition::CONFIRMED_FAILURE:
            {
               const OperationId& operation_id = retained_reconciliation.operation_id;
               const AttemptId& attempt_id = retained_reconciliation.attempt_id;

               if (!execution_result.has_value())
               {
                   recordCoordinationFailure(
                         operation_id,
                         attempt_id,
                         CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                         LifecycleState::RECONCILING,
                         std::nullopt,
                         "CONFIRMED_FAILURE has no authoritative ExecutionResult.");

                   return result;
               }

               const auto retry_safety = assessRetrySafety(*execution_result, execution::ExecutionOutcome::CONFIRMED_FAILURE);

               if (!retry_safety.has_value() || execution_result->operationId() != operation_id || execution_result->attemptId() != attempt_id)
               {
                    recordCoordinationFailure(
                          operation_id,
                          attempt_id,
                          CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                          LifecycleState::RECONCILING,
                          std::nullopt,
                          "CONFIRMED_FAILURE could not establish retry safety from its exact ExecutionResult.");

                   return result;
               }

               //Retrieve the registered Operation.

               Operation* operation = nullptr;

               try
               {
                  operation = operation_registry_.findOperation(operation_id);
               }
               catch (const std::exception& exception)
               {
                     recordCoordinationFailure(
                            operation_id,
                            attempt_id,
                            CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                            LifecycleState::RECONCILING,
                            std::nullopt,
                            std::string("OperationRegistry lookup failed while processing CONFIRMED_FAILURE: ") +
                            exception.what());

                     return result;
              }
              catch (...)
              {
                     recordCoordinationFailure(
                            operation_id,
                            attempt_id,
                            CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                            LifecycleState::RECONCILING,
                            std::nullopt,
                            "OperationRegistry lookup threw an unknown exception while processing CONFIRMED_FAILURE.");

                     return result;
              }

              if (operation == nullptr)
              {
                      recordCoordinationFailure(
                            operation_id,
                            attempt_id,
                            CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                            LifecycleState::RECONCILING,
                            std::nullopt,
                            "CONFIRMED_FAILURE references an Operation that is no longer registered.");

                      return result;
             }

            //Validate Operation identity and lifecycle.

            const auto operation_identity = invokeOperation([&]()
            {
                     return operation->getOperationId();
            }, operation_id, attempt_id,
                             CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                             LifecycleState::RECONCILING,
                             std::nullopt,
                             "Operation identity lookup failed while processing CONFIRMED_FAILURE: ",
                             std::nullopt);

            if (!operation_identity.has_value())
            {
                     return result;
            }

            if (*operation_identity != operation_id)
            {
                     recordCoordinationFailure(
                              operation_id,
                              attempt_id,
                              CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                              LifecycleState::RECONCILING,
                              std::nullopt,
                              "CONFIRMED_FAILURE Operation identity does not match the registered Operation.");

                     return result;
            }

            const auto lifecycle = invokeOperation([&]()
            {
                     return operation->getLifecycleState();
            }, operation_id, attempt_id,
                              CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                              LifecycleState::RECONCILING,
                              std::nullopt,
                              "Operation lifecycle lookup failed while processing CONFIRMED_FAILURE: ",
                              std::nullopt);

            if (!lifecycle.has_value())
            {
                    return result;
            }

            if (*lifecycle != LifecycleState::RECONCILING)
            {
                    recordCoordinationFailure(
                                operation_id,
                                attempt_id,
                                CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                                LifecycleState::RECONCILING,
                                std::nullopt,
                                "CONFIRMED_FAILURE requires the Operation to be in RECONCILING.");

                    return result;
            }

           // Retrieve and validate the exact Attempt.

           const auto attempt_result = invokeOperation([&]()
           {
                    return operation->findAttempt(attempt_id);
           }, operation_id, attempt_id,
                                CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                                LifecycleState::RECONCILING,
                                std::nullopt,
                                "Operation::findAttempt() failed while processing CONFIRMED_FAILURE: ",
                                std::nullopt);

           if (!attempt_result.has_value())
           {
                    return result;
           }

           if (!attempt_result->has_value())
           {
                     recordCoordinationFailure(
                                 operation_id,
                                 attempt_id,
                                 CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                                 LifecycleState::RECONCILING,
                                 std::nullopt,
                                 "CONFIRMED_FAILURE references an AttemptId absent from the Operation.");

                    return result;
            }

            const ExecutionAttemptSnapshot& candidate_attempt = **attempt_result;

             if (candidate_attempt.operation_id != operation_id || candidate_attempt.attempt_id != attempt_id || candidate_attempt.attempt_number == 0)
             {
                    recordCoordinationFailure(
                                 operation_id,
                                 attempt_id,
                                 CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                                 LifecycleState::RECONCILING,
                                 candidate_attempt.status,
                                 "CONFIRMED_FAILURE Attempt identity or attempt number is invalid.",
                                 candidate_attempt.verification_outcome);

                    return result;
              }

             //Classify the reconciliation candidate.

             const bool execution_candidate = (candidate_attempt.status == ExecutionStatus::PENDING || candidate_attempt.status == ExecutionStatus::UNKNOWN) &&
             !candidate_attempt.verification_outcome.has_value();

             const bool verification_candidate = candidate_attempt.status == ExecutionStatus::SUCCEEDED && candidate_attempt.verification_outcome.has_value() &&
             (*candidate_attempt.verification_outcome == verification::VerificationOutcome::UNABLE_TO_VERIFY || *candidate_attempt.verification_outcome ==
             verification::VerificationOutcome::ERROR);

             // A confirmed execution failure contradicts an already-confirmed
             // execution success. Never downgrade SUCCEEDED to FAILED.

             if (verification_candidate)
             {
                    recordCoordinationFailure(
                                   operation_id,
                                   attempt_id,
                                   CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                                   LifecycleState::RECONCILING,
                                   ExecutionStatus::SUCCEEDED,
                                   "CONFIRMED_FAILURE contradicts an Attempt whose execution status is already SUCCEEDED. "
                                   "The existing execution and verification outcomes have been preserved.",
                                   candidate_attempt.verification_outcome);

                     return result;
              }

              if (!execution_candidate)
              {
                     recordCoordinationFailure(
                                    operation_id,
                                    attempt_id,
                                    CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                                    LifecycleState::RECONCILING,
                                    candidate_attempt.status,
                                    "CONFIRMED_FAILURE does not match a valid execution reconciliation candidate.",
                                    candidate_attempt.verification_outcome);

                      return result;
              }

              // Validate the retained reconciliation target before mutating state.

              const auto processing_record_iterator = operation_processing_records_.find(operation_id.getValue());

              if (processing_record_iterator == operation_processing_records_.end() || !processing_record_iterator->second.reconciliation_attempt_id.has_value() ||
              *processing_record_iterator->second.reconciliation_attempt_id != attempt_id)
              {
                        recordCoordinationFailure(
                                     operation_id,
                                     attempt_id,
                                     CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                                     LifecycleState::RECONCILING,
                                     candidate_attempt.status,
                                     "CONFIRMED_FAILURE could not validate the exact retained reconciliation target.");

                      return result;
              }

              const std::uint32_t attempt_number = candidate_attempt.attempt_number;

              //Retain the confirmed execution failure.

              AttemptStatusUpdateAuthorization attempt_authorization{operation_id, attempt_id, candidate_attempt.status, ExecutionStatus::FAILED};

              const auto attempt_update = invokeOperation([&]()
              {
                      return operation->tryUpdateAttemptStatus(attempt_authorization);
              }, operation_id, attempt_id, CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING, LifecycleState::RECONCILING,
                 candidate_attempt.status, "Attempt status update threw while retaining CONFIRMED_FAILURE: ", std::nullopt);

              if (!attempt_update.has_value())
              {
                       return result;
              }

              if (*attempt_update != AttemptUpdateResult::UPDATED)
              {
                       recordCoordinationFailure(
                                        operation_id,
                                        attempt_id,
                                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                                        LifecycleState::RECONCILING,
                                        candidate_attempt.status,
                                        "Runtime could not update the reconciled execution Attempt to FAILED.");

                       return result;
              }

              // Validate the execution-status update before proceeding.

              const auto failed_attempt_snapshot = invokeOperation([&]()
              {
                       return operation->findAttempt(attempt_id);
              }, operation_id, attempt_id, CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING, LifecycleState::RECONCILING, ExecutionStatus::FAILED,
                 "Attempt lookup threw after retaining CONFIRMED_FAILURE: ", std::nullopt);

              if (!failed_attempt_snapshot.has_value())
              {
                       return result;
              }

              if (!failed_attempt_snapshot->has_value() || (*failed_attempt_snapshot)->operation_id != operation_id ||
                 (*failed_attempt_snapshot)->attempt_id != attempt_id || (*failed_attempt_snapshot)->attempt_number != attempt_number ||
                 (*failed_attempt_snapshot)->status != ExecutionStatus::FAILED || (*failed_attempt_snapshot)->verification_outcome.has_value())
              {
                     recordCoordinationFailure(
                                          operation_id,
                                          attempt_id,
                                          CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                                          LifecycleState::RECONCILING,
                                          ExecutionStatus::FAILED,
                                          "Attempt postcondition failed after retaining CONFIRMED_FAILURE.");

                       return result;
              }

             // Mark verification as NOT_APPLICABLE.
             //
             // Execution was confirmed unsuccessful; therefore the expected
             // outcome must not be treated as a verification mismatch.

             VerificationStatusUpdateAuthorization verification_authorization{
                                            operation_id,
                                            attempt_id,
                                            std::nullopt,
                                            verification::VerificationOutcome::NOT_APPLICABLE};

              const auto verification_update = invokeOperation([&]()
              {
                     return operation->tryUpdateVerificationOutcome(verification_authorization);
              }, operation_id, attempt_id, CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING, LifecycleState::RECONCILING, ExecutionStatus::FAILED,
                 "Verification outcome update threw while processing CONFIRMED_FAILURE: ", std::nullopt);

              if (!verification_update.has_value())
              {
                     return result;
              }

              if (*verification_update != VerificationOutcomeUpdateResult::UPDATED)
              {
                     recordCoordinationFailure(
                              operation_id,
                              attempt_id,
                              CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                              LifecycleState::RECONCILING,
                              ExecutionStatus::FAILED,
                              "Runtime could not set the failed Attempt verification outcome to NOT_APPLICABLE.");

                     return result;
              }

              // Validate both retained Attempt outcomes.

              const auto finalized_attempt_snapshot = invokeOperation([&]()
              {
                    return operation->findAttempt(attempt_id);
              }, operation_id, attempt_id, CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING, LifecycleState::RECONCILING, ExecutionStatus::FAILED,
                 "Attempt lookup threw after retaining NOT_APPLICABLE: ", verification::VerificationOutcome::NOT_APPLICABLE);

              if (!finalized_attempt_snapshot.has_value())
              {
                    return result;
              }

              if (!finalized_attempt_snapshot->has_value() || (*finalized_attempt_snapshot)->operation_id != operation_id ||
                 (*finalized_attempt_snapshot)->attempt_id != attempt_id || (*finalized_attempt_snapshot)->attempt_number != attempt_number ||
                 (*finalized_attempt_snapshot)->status != ExecutionStatus::FAILED || !(*finalized_attempt_snapshot)->verification_outcome.has_value() ||
                 *(*finalized_attempt_snapshot)->verification_outcome != verification::VerificationOutcome::NOT_APPLICABLE)
              {
                    recordCoordinationFailure(
                             operation_id,
                             attempt_id,
                             CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                             LifecycleState::RECONCILING,
                             ExecutionStatus::FAILED,
                             "Attempt postcondition failed after retaining FAILED and NOT_APPLICABLE.",
                             verification::VerificationOutcome::NOT_APPLICABLE);

                     return result;
              }

             //Transition RECONCILING -> RECOVERING.

             LifecycleAuthorization recovering_authorization{
                             operation_id,
                             LifecycleState::RECONCILING,
                             LifecycleState::RECOVERING};

              const auto recovering_transition = invokeOperation([&]()
              {
                     return operation->tryTransitionLifecycleState(recovering_authorization);
              }, operation_id, attempt_id, CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING, LifecycleState::RECONCILING, ExecutionStatus::FAILED,
                 "Lifecycle transition to RECOVERING threw: ", verification::VerificationOutcome::NOT_APPLICABLE);

              if (!recovering_transition.has_value())
              {
                     return result;
              }

              if (*recovering_transition != LifecycleTransitionResult::TRANSITIONED)
              {
                     recordCoordinationFailure(
                             operation_id,
                             attempt_id,
                             CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                             LifecycleState::RECONCILING,
                             ExecutionStatus::FAILED,
                             "Runtime could not transition the Operation from RECONCILING to RECOVERING.",
                             verification::VerificationOutcome::NOT_APPLICABLE);

                      return result;
               }

               const auto recovering_state = invokeOperation([&]()
               {
                       return operation->getLifecycleState();
               }, operation_id, attempt_id, CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING, LifecycleState::RECOVERING, ExecutionStatus::FAILED,
                  "Lifecycle lookup threw after transition to RECOVERING: ", verification::VerificationOutcome::NOT_APPLICABLE);

               if (!recovering_state.has_value())
               {
                        return result;
               }

              if (*recovering_state != LifecycleState::RECOVERING)
              {
                        recordCoordinationFailure(
                                 operation_id,
                                 attempt_id,
                                 CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                                 LifecycleState::RECOVERING,
                                 ExecutionStatus::FAILED,
                                 "Lifecycle postcondition failed: Operation did not retain RECOVERING.",
                                 verification::VerificationOutcome::NOT_APPLICABLE);

                        return result;
              }

             // Process the confirmed failure through the shared recovery path.
            const ConfirmedFailureRecoveryResult recovery_result = processConfirmedExecutionFailureRecovery(
                              operation,
                              operation_id,
                              attempt_id,
                              attempt_number,
                              *execution_result,
                              CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING);

            if (recovery_result == ConfirmedFailureRecoveryResult::COORDINATION_FAILURE)
            {
                      return result;
            }

           // Retire only this exact reconciliation target, and only after
           // the shared recovery processing has reached a valid disposition.
           const auto final_record_iterator = operation_processing_records_.find(operation_id.getValue());

           if (final_record_iterator == operation_processing_records_.end() || !final_record_iterator->second.reconciliation_attempt_id.has_value() ||
           *final_record_iterator->second.reconciliation_attempt_id != attempt_id)
           {
               recordCoordinationFailure(
                     operation_id,
                     attempt_id,
                     CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                     recovery_result == ConfirmedFailureRecoveryResult::RETRY_PREPARED ? LifecycleState::READY : LifecycleState::FAILED,
                     recovery_result == ConfirmedFailureRecoveryResult::RETRY_PREPARED ? ExecutionStatus::NOT_STARTED : ExecutionStatus::FAILED,
                     "Confirmed-failure recovery could not retire its exact reconciliation target.", recovery_result == ConfirmedFailureRecoveryResult::RETRY_PREPARED
                     ? std::nullopt : std::optional<verification::VerificationOutcome>{verification::VerificationOutcome::NOT_APPLICABLE});

               return result;
           }

           final_record_iterator->second.reconciliation_attempt_id.reset();

           // Retry preparation is complete, or the Operation is terminal.
           // Do not execute a newly prepared Attempt in this reconciliation branch.
           break;

           }

            case recovery::ReconciliationDisposition::PENDING:
            case recovery::ReconciliationDisposition::UNKNOWN:
            case recovery::ReconciliationDisposition::NO_RECORDED_RESULT:
            case recovery::ReconciliationDisposition::QUERY_ERROR:
            {
                // Nonterminal. Preserve the existing Operation and
                // Attempt state. A later advancement may query again
                // while the configured limits permit it.
                break;
            }

            case recovery::ReconciliationDisposition::QUERY_LIMIT_EXHAUSTED:
            case recovery::ReconciliationDisposition::PROCESSING_DURATION_EXHAUSTED:
            {
                const OperationId& operation_id = retained_reconciliation.operation_id;
                const AttemptId& attempt_id = retained_reconciliation.attempt_id;

                //Validate the retained processing record and exact target.

                const auto processing_record_iterator = operation_processing_records_.find(operation_id.getValue());

                if (processing_record_iterator == operation_processing_records_.end() ||
                    !processing_record_iterator->second.reconciliation_attempt_id.has_value() ||
                    *processing_record_iterator->second.reconciliation_attempt_id != attempt_id ||
                    processing_record_iterator->second.automatic_reconciliation_exhausted)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        std::nullopt,
                        "Exhaustion handling could not validate the active processing record and exact reconciliation target.");

                    return result;
                }

                //Retrieve the registered Operation.

                Operation* operation = nullptr;

                try
                {
                    operation = operation_registry_.findOperation(operation_id);
                }
                catch (const std::exception& exception)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        std::nullopt,
                        std::string("OperationRegistry lookup failed during exhaustion handling: ") +
                            exception.what());

                    return result;
                }
                catch (...)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        std::nullopt,
                        "OperationRegistry lookup threw an unknown exception during exhaustion handling.");

                    return result;
                }

                if (operation == nullptr)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        std::nullopt,
                        "Exhaustion handling references an Operation that is no longer registered.");

                    return result;
                }

                //Validate Operation identity and lifecycle.

                const auto operation_identity_result = invokeOperation([&]()
                {
                    return operation->getOperationId();
                }, operation_id, attempt_id,
                   CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                   LifecycleState::RECONCILING, std::nullopt,
                   "Operation identity lookup failed during exhaustion handling: ",
                   std::nullopt);

                if (!operation_identity_result.has_value())
                {
                    return result;
                }

                if (*operation_identity_result != operation_id)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        std::nullopt,
                        "Exhaustion handling found an Operation identity mismatch.");

                    return result;
                }

                const auto lifecycle_result = invokeOperation([&]()
                {
                    return operation->getLifecycleState();
                }, operation_id, attempt_id,
                   CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                   LifecycleState::RECONCILING, std::nullopt,
                   "Operation lifecycle lookup failed during exhaustion handling: ",
                   std::nullopt);

                if (!lifecycle_result.has_value())
                {
                    return result;
                }

                if (*lifecycle_result != LifecycleState::RECONCILING)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        std::nullopt,
                        "Exhaustion handling requires the Operation to remain in RECONCILING.");

                    return result;
                }

                //Retrieve and classify the exact Attempt.

                const auto attempt_result = invokeOperation([&]()
                {
                    return operation->findAttempt(attempt_id);
                }, operation_id, attempt_id,
                   CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                   LifecycleState::RECONCILING, std::nullopt,
                   "Attempt lookup failed during exhaustion handling: ",
                   std::nullopt);

                if (!attempt_result.has_value())
                {
                    return result;
                }

                if (!attempt_result->has_value())
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        std::nullopt,
                        "Exhaustion handling could not find the exact retained Attempt.");

                    return result;
                }

                const ExecutionAttemptSnapshot& attempt = **attempt_result;

                if (attempt.operation_id != operation_id || attempt.attempt_id != attempt_id || attempt.attempt_number == 0)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        attempt.status,
                        "Exhaustion handling found an invalid Attempt identity or attempt number.",
                        attempt.verification_outcome);

                    return result;
                }

                const bool unresolved_execution = (attempt.status == ExecutionStatus::PENDING ||
                     attempt.status == ExecutionStatus::UNKNOWN) && !attempt.verification_outcome.has_value();

                const bool unresolved_verification = attempt.status == ExecutionStatus::SUCCEEDED && attempt.verification_outcome.has_value() &&
                           (*attempt.verification_outcome == verification::VerificationOutcome::UNABLE_TO_VERIFY || *attempt.verification_outcome ==
                            verification::VerificationOutcome::ERROR);

                if (!unresolved_execution && !unresolved_verification)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        attempt.status,
                        "Exhaustion was reported for an Attempt that is not in a valid unresolved execution or verification state.",
                        attempt.verification_outcome);

                    return result;
                }

                // Confirm that the retained Attempt is the Operation's latest Attempt.

                const auto attempt_count_result = invokeOperation([&]()
                {
                    return operation->getAttemptCount();
                }, operation_id, attempt_id,
                   CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                   LifecycleState::RECONCILING, attempt.status,
                   "Operation attempt-count lookup failed during exhaustion handling: ",
                   attempt.verification_outcome);

                if (!attempt_count_result.has_value())
                {
                    return result;
                }

                if (*attempt_count_result == 0 || *attempt_count_result != static_cast<std::size_t>(attempt.attempt_number))
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        attempt.status,
                        "The reconciliation target is not the Operation's latest Attempt.",
                        attempt.verification_outcome);

                    return result;
                }

                // Activate or retain the unresolved-operation hold.
                //
                // PENDING did not require this hold while bounded
                // reconciliation was available. Once the limits are
                // exhausted, the Operation becomes unresolved.
                //
                // UNKNOWN already activated the hold. Re-activation
                // preserves the existing Runtime-owned restriction.

                activateUnresolvedOperationHold(operation_id, attempt_id);

                //Transition RECONCILING -> UNRESOLVED.

                LifecycleAuthorization unresolved_authorization{
                    operation_id,
                    LifecycleState::RECONCILING,
                    LifecycleState::UNRESOLVED
                };

                const auto unresolved_transition = invokeOperation([&]()
                {
                    return operation->tryTransitionLifecycleState(unresolved_authorization);
                }, operation_id, attempt_id,
                   CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                   LifecycleState::RECONCILING, attempt.status,
                   "Operation lifecycle transition to UNRESOLVED failed: ",
                   attempt.verification_outcome);

                if (!unresolved_transition.has_value())
                {
                    return result;
                }

                if (*unresolved_transition != LifecycleTransitionResult::TRANSITIONED)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::RECONCILING,
                        attempt.status,
                        "Operation could not transition from RECONCILING to UNRESOLVED.",
                        attempt.verification_outcome);

                    return result;
                }

                // Validate the lifecycle postcondition.

                const auto resulting_lifecycle = invokeOperation([&]()
                {
                    return operation->getLifecycleState();
                }, operation_id, attempt_id,
                   CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                   LifecycleState::UNRESOLVED, attempt.status,
                   "Operation lifecycle postcondition lookup failed after entering UNRESOLVED: ",
                   attempt.verification_outcome);

                if (!resulting_lifecycle.has_value())
                {
                    return result;
                }

                if (*resulting_lifecycle != LifecycleState::UNRESOLVED)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::UNRESOLVED,
                        attempt.status,
                        "Operation did not retain UNRESOLVED after the lifecycle transition.",
                        attempt.verification_outcome);

                    return result;
                }

                // Validate that the exact Attempt remains unchanged.

                const auto retained_attempt_result = invokeOperation([&]()
                {
                    return operation->findAttempt(attempt_id);
                }, operation_id, attempt_id,
                   CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                   LifecycleState::UNRESOLVED, attempt.status,
                   "Attempt postcondition lookup failed after entering UNRESOLVED: ",
                   attempt.verification_outcome);

                if (!retained_attempt_result.has_value())
                {
                    return result;
                }

                if (!retained_attempt_result->has_value())
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::UNRESOLVED,
                        attempt.status,
                        "The exact Attempt disappeared after the Operation entered UNRESOLVED.",
                        attempt.verification_outcome);

                    return result;
                }

                const ExecutionAttemptSnapshot& retained_attempt = **retained_attempt_result;

                if (retained_attempt.operation_id != operation_id ||
                    retained_attempt.attempt_id != attempt_id ||
                    retained_attempt.attempt_number != attempt.attempt_number ||
                    retained_attempt.status != attempt.status ||
                    retained_attempt.verification_outcome != attempt.verification_outcome)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                        LifecycleState::UNRESOLVED,
                        retained_attempt.status,
                        "Attempt state changed unexpectedly while the Operation entered UNRESOLVED.",
                        retained_attempt.verification_outcome);

                    return result;
                }

                // Stop automatic reconciliation but preserve
                // the exact target and processing record for late resolution.
                //
                // Do not reset reconciliation_attempt_id.
                // Do not erase the processing record.
                // Do not release the unresolved-operation hold.

                processing_record_iterator->second.automatic_reconciliation_exhausted = true;

                break;
            }

            case recovery::ReconciliationDisposition::INVALID_RESULT_IDENTITY:
            case recovery::ReconciliationDisposition::INVALID_CONTEXT:
            case recovery::ReconciliationDisposition::INVALID_EXECUTION_RESULT:
            case recovery::ReconciliationDisposition::CONFIGURATION_ERROR:
            {
                recordCoordinationFailure(
                    retained_reconciliation.operation_id,
                    retained_reconciliation.attempt_id,
                    CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                    LifecycleState::RECONCILING,
                    std::nullopt,
                    "ReconciliationCoordinator reported an invalid identity, context, execution result, or configuration condition."
                    " Runtime cannot safely process this result.");

                return result;
            }

            default:
            {
                recordCoordinationFailure(
                    retained_reconciliation.operation_id,
                    retained_reconciliation.attempt_id,
                    CoordinationFailureStage::RECONCILIATION_DISPOSITION_HANDLING,
                    LifecycleState::RECONCILING,
                    std::nullopt,
                    "Runtime encountered an unrecognized reconciliation disposition.");

                return result;
            }
        }
    }

    // Step 5.2: Advance release of the shared unresolved-operation hold.
    //
    // All registered Operations have been reconciled above.
    // Release is attempted only after the Registry snapshot and
    // retained cooldown state have been refreshed.
    if (unresolved_operation_hold_active_)
    {
        if (!result.restriction_resolution_result.has_value())
        {
            // Registry resolution evidence is unavailable.
            // Fail closed and do not enter execution dispatch.
            return result;
        }

        advanceUnresolvedOperationHoldRelease(result.restriction_resolution_result.value());

        // A release-protocol failure activates the independent
        // Runtime Coordination Hold. Stop this advancement.
        if (runtime_coordination_hold_active_)
        {
            return result;
        }
    }

    // Step 5.3: Observe executor health before entering execution dispatch.
    //
    // One health query per advancement counts as one observation.
    // Continue observing while a provisional local health block is active,
    // even when no confirmed barriers are currently available.
    //
    // Once Registry restriction processing begins, the local block remains
    // active. Registry lifecycle handling is performed separately.

    if (executor_health_restriction_state_ == ExecutorHealthRestrictionState::INACTIVE)
    {
        if (!confirmed_operation_keys.empty() || executor_health_dispatch_blocked_)
        {
            const auto health_status = action_executor_.queryExecutorHealthStatus();

            switch (health_status)
            {
                case execution::ExecutorHealthStatus::HEALTHY:
                {
                    consecutive_unhealthy_executor_observations_ = 0;
                    executor_health_dispatch_blocked_ = false;
                    break;
                }

                case execution::ExecutorHealthStatus::UNHEALTHY:
                {
                    executor_health_dispatch_blocked_ = true;

                    if (consecutive_unhealthy_executor_observations_ < executor_health_unhealthy_observation_threshold_)
                    {
                         ++consecutive_unhealthy_executor_observations_;
                    }

                    if (consecutive_unhealthy_executor_observations_ >= executor_health_unhealthy_observation_threshold_)
                    {
                       executor_health_restriction_state_ = ExecutorHealthRestrictionState::REGISTRATION_REQUIRED;
                    }

                    break;
                }

                case execution::ExecutorHealthStatus::NOT_ESTABLISHED:
                {
                    // Block dispatch, but neither increment nor reset
                    // the consecutive UNHEALTHY observation count.
                    executor_health_dispatch_blocked_ = true;
                    break;
                }

                default:
                {
                    // An unrecognized health status must fail closed.
                    // Preserve the existing consecutive observation count.
                    executor_health_dispatch_blocked_ = true;
                    break;
                }
            }
        }
    }
    else
    {
        // Registry restriction processing has started. The local
        // dispatch block remains active until its release is confirmed.
        executor_health_dispatch_blocked_ = true;
    }

    if (!result.restriction_resolution_result.has_value())
    {
        executor_health_dispatch_blocked_ = true;
        return result;
    }

    advanceExecutorHealthRestriction(result.restriction_resolution_result.value());

    // Step 5.3.1: Register the independent executor-health restriction
    //after the configured consecutive UNHEALTHY observation threshold.

    if (executor_health_restriction_state_ == ExecutorHealthRestrictionState::REGISTRATION_REQUIRED)
    {
        // Keep the local dispatch block active before interacting
        // with the Registry.
        executor_health_dispatch_blocked_ = true;

        try
        {
            // Generate one stable restriction ID for this lifecycle.
            if (!executor_health_restriction_id_.has_value())
            {
                executor_health_restriction_id_.emplace(identifier_provider_.nextRestrictionId());
            }

            // Start the cooldown at the threshold observation,
            // not when Registry registration eventually completes.
            if (!executor_health_cooldown_until_.has_value())
            {
                executor_health_cooldown_until_.emplace(clock_.now() + std::chrono::seconds{60});
            }

            const std::string reason =
                  "Executor health reached the configured consecutive UNHEALTHY "
                  "observation threshold. New execution dispatch is blocked.";

            RestrictionActivationAuthorization authorization(
                executor_health_restriction_id_.value(),
                RestrictionType::EXECUTOR_HEALTH,
                std::nullopt,
                reason
            );

            // Enter pending before invoking the Registry.
            const RestrictionRegistrationResult registration_result = restriction_registry_.registerRestriction(authorization);

            switch (registration_result)
            {
                case RestrictionRegistrationResult::REGISTERED:
                {
                    const auto restriction = restriction_registry_.getRestriction(executor_health_restriction_id_.value());

                    if (!restriction.has_value() || restriction->restriction_id != executor_health_restriction_id_.value() ||
                        restriction->restriction_type != RestrictionType::EXECUTOR_HEALTH ||
                        restriction->status != RestrictionStatus::ACTIVE || restriction->expires_at.has_value() || restriction->version != 1U)
                    {
                        executor_health_restriction_state_ = ExecutorHealthRestrictionState::REGISTRATION_FAILED;

                        try
                        {
                            (void)activateRuntimeCoordinationHold("Executor-health restriction registration could not be verified against the Registry.");
                        }
                        catch (...)
                        {
                            // The local executor-health block remains active.
                        }

                        return result;
                    }

                    executor_health_restriction_state_ = ExecutorHealthRestrictionState::ACTIVE;

                    break;
                }

                case RestrictionRegistrationResult::PENDING:
                {
                    // The Registry retains the original transaction.
                    // Do not submit another registration for this ID.
                    executor_health_restriction_state_ = ExecutorHealthRestrictionState::REGISTRATION_PENDING;

                    break;
                }

                default:
                {
                    executor_health_restriction_state_ = ExecutorHealthRestrictionState::REGISTRATION_FAILED;

                    try
                    {
                        (void)activateRuntimeCoordinationHold("Executor-health restriction registration failed definitively.");
                    }
                    catch (...)
                    {
                        // The local executor-health block remains active.
                    }

                    return result;
                }
            }
        }
        catch (...)
        {
            executor_health_restriction_state_ = ExecutorHealthRestrictionState::REGISTRATION_FAILED;

            try
            {
                (void)activateRuntimeCoordinationHold("An exception occurred while registering the executor-health restriction.");
            }
            catch (...)
            {
                // Preserve the local fail-closed dispatch block.
            }

            return result;
        }
    }

    // Step 5.3.2: Reassess executor health after the
    // Runtime-owned cooldown has expired.
    //
    // The Registry restriction is deliberately non-expiring.
    // Only Runtime may initiate its release after an explicit
    // HEALTHY observation.

    if (executor_health_restriction_state_ == ExecutorHealthRestrictionState::ACTIVE)
    {
        // The local dispatch block remains active throughout
        // cooldown reassessment and Registry release.
        executor_health_dispatch_blocked_ = true;

        auto failClosed = [&](const char* reason) noexcept
        {
            executor_health_restriction_state_ = ExecutorHealthRestrictionState::RELEASE_FAILED;

            executor_health_dispatch_blocked_ = true;

            try
            {
                (void)activateRuntimeCoordinationHold(reason);
            }
            catch (...)
            {
                // Preserve the local coordination safety latch.
                runtime_coordination_hold_active_ = true;
            }
        };

        try
        {
            // A missing deadline while the restriction is ACTIVE
            // represents an inconsistent Runtime state.
            if (!executor_health_cooldown_until_.has_value())
            {
                failClosed("Active executor-health restriction has no retained cooldown deadline.");

                return result;
            }

            const TimePoint current_time = clock_.now();

            // Do not query health before the cooldown expires.
            if (current_time < executor_health_cooldown_until_.value())
            {
                return result;
            }

            // Exactly one health observation at this reassessment.
            const execution::ExecutorHealthStatus health_status = action_executor_.queryExecutorHealthStatus();

            switch (health_status)
            {
                case execution::ExecutorHealthStatus::UNHEALTHY:
                case execution::ExecutorHealthStatus::NOT_ESTABLISHED:
                {
                    // Retain the active Registry restriction.
                    // Extend from the current time, not the old deadline.
                    executor_health_cooldown_until_.emplace(current_time + std::chrono::seconds{60});

                    return result;
                }

                case execution::ExecutorHealthStatus::HEALTHY:
                {
                    break;
                }

                default:
                {
                    failClosed("Executor-health reassessment returned an unrecognized health status.");

                    return result;
                }
            }

            // HEALTHY: validate the exact retained Registry record
            // before initiating release.
            if (!executor_health_restriction_id_.has_value())
            {
                failClosed("Executor-health release has no retained restriction ID.");

                return result;
            }

            const RestrictionId& restriction_id = executor_health_restriction_id_.value();

            const std::optional<RestrictionSnapshot> restriction_snapshot = restriction_registry_.getRestriction(restriction_id);

            if (!restriction_snapshot.has_value() ||
                restriction_snapshot->restriction_id != restriction_id ||
                restriction_snapshot->restriction_type != RestrictionType::EXECUTOR_HEALTH ||
                restriction_snapshot->status != RestrictionStatus::ACTIVE ||
                restriction_snapshot->expires_at.has_value() ||
                restriction_snapshot->version == 0U)
            {
                failClosed("Executor-health Registry record failed validation before release.");

                return result;
            }

            const std::uint64_t expected_version = restriction_snapshot->version;

            // Registry release increments the version.
            // Prevent unsigned integer overflow.
            if (expected_version ==
                std::numeric_limits<std::uint64_t>::max())
            {
                failClosed("Executor-health Registry version is exhausted; release cannot be authorized.");

                return result;
            }

            // Retain the expected version and enter RELEASE_PENDING
            // before invoking the Registry.
            executor_health_release_expected_version_ = expected_version;

            executor_health_restriction_state_ = ExecutorHealthRestrictionState::RELEASE_PENDING;

            const std::string release_reason = "Executor health was explicitly confirmed HEALTHY after the Runtime-owned cooldown.";

            RestrictionReleaseAuthorization authorization(
                restriction_id,
                RestrictionType::EXECUTOR_HEALTH,
                expected_version,
                release_reason
            );

            // Submit the release exactly once.
            const RestrictionReleaseResult release_result = restriction_registry_.releaseRestriction(authorization);

            switch (release_result)
            {
                case RestrictionReleaseResult::PENDING:
                {
                    // The Registry retains the original transaction.
                    // Verify that the record remains ACTIVE at the
                    // expected version. Do not submit another release.
                    const std::optional<RestrictionSnapshot> pending_snapshot = restriction_registry_.getRestriction(restriction_id);

                    if (!pending_snapshot.has_value() ||
                        pending_snapshot->restriction_id != restriction_id ||
                        pending_snapshot->restriction_type != RestrictionType::EXECUTOR_HEALTH ||
                        pending_snapshot->status != RestrictionStatus::ACTIVE ||
                        pending_snapshot->expires_at.has_value() ||
                        pending_snapshot->version != expected_version)
                    {
                        failClosed("Pending executor-health release did not preserve the expected Registry state.");
                    }

                    return result;
                }

                case RestrictionReleaseResult::RELEASED:
                {
                    // Verify the exact committed Registry transition.
                    const std::optional<RestrictionSnapshot> released_snapshot = restriction_registry_.getRestriction(restriction_id);

                    if (!released_snapshot.has_value() ||
                        released_snapshot->restriction_id != restriction_id ||
                        released_snapshot->restriction_type != RestrictionType::EXECUTOR_HEALTH ||
                        released_snapshot->status != RestrictionStatus::RELEASED ||
                        released_snapshot->expires_at.has_value() ||
                        released_snapshot->version != expected_version + 1U)
                    {
                        failClosed("Registry reported executor-health release without the expected committed version.");

                        return result;
                    }

                    // Registry release is confirmed.
                    // Retire the local restriction state.
                    executor_health_release_expected_version_.reset();
                    executor_health_cooldown_until_.reset();
                    executor_health_restriction_id_.reset();

                    consecutive_unhealthy_executor_observations_ = 0;

                    executor_health_restriction_state_ = ExecutorHealthRestrictionState::INACTIVE;

                    // Important: do not clear this latch here.
                    // A subsequent advancement must obtain a fresh
                    // HEALTHY observation before dispatch resumes.
                    executor_health_dispatch_blocked_ = true;

                    return result;
                }

                default:
                {
                    failClosed("Restriction Registry did not confirm executor-health release.");

                    return result;
                }
            }
        }
        catch (...)
        {
            // Do not assume that an exception means the Registry
            // transaction was not submitted. Preserve the local
            // block and fail closed; never blindly resubmit release.
            failClosed("Exception occurred during executor-health cooldown reassessment or Registry release.");

            return result;
        }
    }

    if (executor_health_dispatch_blocked_)
    {
        // Reconciliation has already been processed above.
        // Do not hand off any new execution attempts.
        return result;
    }

    // Step 6: Process confirmed barriers in deterministic order.
    //
    // Each confirmed barrier is a one-time handoff.
    // Once handed off, it is removed from both Runtime-owned
    // containers and cannot authorize another dispatch.

    for (const std::string& operation_key : confirmed_operation_keys)
    {

        // A late-resolution cooldown blocks execution dispatch,
        // including Operations admitted before the cooldown began.
        if (late_resolution_cooldown_until_.has_value() && clock_.now() < late_resolution_cooldown_until_.value())
        {
            // Do not dispatch confirmed barriers during the cooldown.
            // Continue the function so existing Operations can still
            // be reconciled.
            break;
        }

        // An unresolved execution outcome blocks all subsequent
        // execution dispatch. Logger advancement and reconciliation
        // have already occurred earlier in this function.
        if (unresolved_operation_hold_active_)
        {
                // Stop new execution dispatch, but continue after this loop
                // so already-running Operations can still be reconciled.
              break;
        }

        auto barrier_iterator = pending_pre_execution_barriers_.find(operation_key);

        if (barrier_iterator == pending_pre_execution_barriers_.end())
        {
            recordBarrierInvariantFailure(
                OperationId{operation_key},
                std::nullopt,
                LifecycleState::READY,
                std::nullopt,
                "Confirmed pre-execution barrier disappeared before dispatch.");

            return result;
        }

        const auto* event_payload = std::get_if<ExecutionAuthorizationIntentEvent>(&barrier_iterator->second.event.getData().payload);

        if (event_payload == nullptr)
        {
            recordBarrierInvariantFailure(
                OperationId{operation_key},
                std::nullopt,
                LifecycleState::READY,
                std::nullopt,
                "Confirmed barrier contains an invalid event payload.");

            return result;
        }

        const OperationId operation_id = event_payload->operation_id;
        const AttemptId attempt_id = event_payload->attempt_id;
        const std::uint32_t attempt_number = event_payload->attempt_number;

        if (operation_id.getValue() != operation_key)
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                LifecycleState::READY,
                ExecutionStatus::NOT_STARTED,
                "Pre-execution barrier key does not match its OperationId.");

            return result;
        }

        // Step 6.1: Retrieve the registered Operation.

        Operation* operation = nullptr;

        try
        {
            operation = operation_registry_.findOperation(operation_id);
        }
        catch (const std::exception& exception)
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                LifecycleState::READY,
                ExecutionStatus::NOT_STARTED,
                std::string("OperationRegistry lookup threw for a confirmed barrier: ") + exception.what());

            return result;
        }
        catch (...)
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                LifecycleState::READY,
                ExecutionStatus::NOT_STARTED,
                "OperationRegistry lookup threw an unknown exception for a confirmed barrier.");

            return result;
        }

        if (operation == nullptr)
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                LifecycleState::READY,
                ExecutionStatus::NOT_STARTED,
                "Confirmed barrier references an unregistered Operation.");

            return result;
        }

        // Step 6.2: Validate Operation identity and lifecycle.

        const auto operation_identity_result = invokeOperation([&]()
        {
            return operation->getOperationId();
        }, operation_id, attempt_id,
           CoordinationFailureStage::BARRIER_INVARIANT_VALIDATION,
           LifecycleState::READY, std::nullopt,
           "Operation::getOperationId() threw during barrier validation: ",
           std::nullopt);

        if (!operation_identity_result.has_value())
        {
            return result;
        }

        if (*operation_identity_result != operation_id)
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                LifecycleState::READY,
                std::nullopt,
                "Registered Operation identity does not match its barrier.");

            return result;
        }

        const auto lifecycle_state_result = invokeOperation([&]()
        {
            return operation->getLifecycleState();
        }, operation_id, attempt_id,
           CoordinationFailureStage::BARRIER_INVARIANT_VALIDATION,
           LifecycleState::READY, std::nullopt,
           "Operation::getLifecycleState() threw during initial barrier validation: ",
           std::nullopt);

        if (!lifecycle_state_result.has_value())
        {
            return result;
        }

        if (*lifecycle_state_result != LifecycleState::READY)
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                LifecycleState::READY,
                std::nullopt,
                "Operation is not READY when its pre-execution barrier opens.");

            return result;
        }

        const auto attempt_count_result = invokeOperation([&]()
        {
            return operation->getAttemptCount();
        }, operation_id, attempt_id,
           CoordinationFailureStage::BARRIER_INVARIANT_VALIDATION,
           LifecycleState::READY, std::nullopt,
           "Operation::getAttemptCount() threw during initial barrier validation: ",
           std::nullopt);

        if (!attempt_count_result.has_value())
        {
            return result;
        }

        const std::size_t attempt_count = static_cast<std::size_t>(*attempt_count_result);

        const bool attempt_count_valid = attempt_count > 0U && attempt_count <= static_cast<std::size_t>(
        std::numeric_limits<std::uint32_t>::max()) && attempt_count == static_cast<std::size_t>(attempt_number);

        if (!attempt_count_valid)
        {
           recordBarrierInvariantFailure(
                 operation_id,
                 attempt_id,
                 LifecycleState::READY,
                 std::nullopt,
                 "Confirmed pre-execution barrier does not match the "
                 "Operation's registered Attempt count.");

            return result;
       }

        // Step 6.3: Retrieve and validate the first attempt.

        const auto attempt_lookup_result = invokeOperation([&]()
        {
            return operation->findAttempt(attempt_id);
        }, operation_id, attempt_id,
           CoordinationFailureStage::BARRIER_INVARIANT_VALIDATION,
           LifecycleState::READY, std::nullopt,
           "Operation::findAttempt() threw during initial barrier validation: ",
           std::nullopt);

        if (!attempt_lookup_result.has_value())
        {
            return result;
        }

        // The outer optional represents whether the Operation call
        // completed. The inner optional represents whether the
        // requested attempt exists.

        if (!attempt_lookup_result->has_value())
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                LifecycleState::READY,
                std::nullopt,
                "Confirmed barrier references an attempt that does not exist.");

            return result;
        }

        const ExecutionAttemptSnapshot& attempt_snapshot =
            **attempt_lookup_result;

        if (attempt_snapshot.operation_id != operation_id ||
            attempt_snapshot.attempt_id != attempt_id ||
            attempt_snapshot.attempt_number != attempt_number ||
            attempt_snapshot.status != ExecutionStatus::NOT_STARTED)
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                LifecycleState::READY,
                attempt_snapshot.status,
                "Execution Attempt does not match its confirmed pre-execution barrier.");

            return result;
        }

        // Step 6.4: Obtain the Operation-owned validated action.

        const auto validated_action_result = invokeOperation([&]()
        {
            return operation->getValidatedAction();
        }, operation_id, attempt_id,
           CoordinationFailureStage::BARRIER_INVARIANT_VALIDATION,
           LifecycleState::READY, ExecutionStatus::NOT_STARTED,
           "Operation::getValidatedAction() threw during initial dispatch: ",
           std::nullopt);

        if (!validated_action_result.has_value())
        {
            return result;
        }

        // invokeOperation copies the shared_ptr into its result.
        // Retain this copy for request construction and execution.

        const auto validated_action = *validated_action_result;

        if (!validated_action)
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                LifecycleState::READY,
                ExecutionStatus::NOT_STARTED,
                "Operation has no validated action for execution.");

            return result;
        }


        // Step 6.5: Construct all requests and authorizations
        // before mutating Operation state.
        //
        // RuntimeController is the sole issuer of these tokens.

        execution::ExecutionRequest execution_request{operation_id, attempt_id, attempt_number, validated_action};

        ExecutionAuthorization execution_authorization{operation_id, attempt_id, attempt_number, validated_action};

        AttemptStatusUpdateAuthorization attempt_authorization{operation_id, attempt_id, ExecutionStatus::NOT_STARTED, ExecutionStatus::PENDING};

        LifecycleAuthorization lifecycle_authorization{operation_id, LifecycleState::READY, LifecycleState::EXECUTING};

        // Step 6.6: Authorize NOT_STARTED -> PENDING.

        const auto attempt_update_result = invokeOperation([&]()
        {
           return operation->tryUpdateAttemptStatus(attempt_authorization);
        }, operation_id, attempt_id, CoordinationFailureStage::INITIAL_DISPATCH_ATTEMPT_STATUS_UPDATE, LifecycleState::READY, std::nullopt,
           "Operation::tryUpdateAttemptStatus() threw during initial dispatch: ", std::nullopt);

        if (!attempt_update_result.has_value())
        {
           return result;
        }

        if (*attempt_update_result != AttemptUpdateResult::UPDATED)
        {
            recordCoordinationFailure(operation_id, attempt_id, CoordinationFailureStage::INITIAL_DISPATCH_ATTEMPT_STATUS_UPDATE, LifecycleState::READY,
            std::nullopt, "Runtime could not update the initial execution attempt from NOT_STARTED to PENDING.");

            return result;
        }

        // Step 6.7: Authorize READY -> EXECUTING.
        const auto lifecycle_result = invokeOperation([&]()
        {
            return operation->tryTransitionLifecycleState(lifecycle_authorization);
        }, operation_id, attempt_id, CoordinationFailureStage::INITIAL_DISPATCH_LIFECYCLE_TRANSITION, LifecycleState::READY, ExecutionStatus::PENDING,
          "Operation::tryTransitionLifecycleState() threw during initial dispatch: ", std::nullopt);

        if (!lifecycle_result.has_value())
        {
           return result;
        }

        if (*lifecycle_result != LifecycleTransitionResult::TRANSITIONED)
        {
           recordCoordinationFailure(operation_id, attempt_id, CoordinationFailureStage::INITIAL_DISPATCH_LIFECYCLE_TRANSITION, LifecycleState::READY,
           ExecutionStatus::PENDING,
          "Operation lifecycle transition from READY to EXECUTING failed after its execution attempt became PENDING.");

          return result;
        }

        // Confirm both resulting states before handing off execution.

        const auto dispatch_lifecycle_state_result = invokeOperation([&]()
        {
            return operation->getLifecycleState();
        }, operation_id, attempt_id,
           CoordinationFailureStage::INITIAL_DISPATCH_POSTCONDITION_VALIDATION,
           LifecycleState::EXECUTING, ExecutionStatus::PENDING,
           "Operation::getLifecycleState() threw while validating the initial dispatch postcondition: ",
           std::nullopt);

        if (!dispatch_lifecycle_state_result.has_value())
        {
            return result;
        }

        if (*dispatch_lifecycle_state_result != LifecycleState::EXECUTING)
        {
            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::INITIAL_DISPATCH_POSTCONDITION_VALIDATION,
                LifecycleState::EXECUTING,
                ExecutionStatus::PENDING,
                "Initial dispatch postcondition failed: Operation did not retain the EXECUTING lifecycle state.");

            return result;
        }

        const auto updated_attempt_result = invokeOperation([&]()
        {
            return operation->findAttempt(attempt_id);
        }, operation_id, attempt_id,
           CoordinationFailureStage::INITIAL_DISPATCH_POSTCONDITION_VALIDATION,
           LifecycleState::EXECUTING, std::nullopt,
           "Operation::findAttempt() threw while validating the initial dispatch postcondition: ",
           std::nullopt);

        if (!updated_attempt_result.has_value())
        {
            return result;
        }

        // The outer optional represents successful method invocation.
        // The inner optional represents whether the attempt exists.

        if (!updated_attempt_result->has_value())
        {
            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::INITIAL_DISPATCH_POSTCONDITION_VALIDATION,
                LifecycleState::EXECUTING,
                std::nullopt,
                "Initial dispatch postcondition failed: execution attempt was missing.");

            return result;
        }

        const ExecutionAttemptSnapshot& updated_attempt = **updated_attempt_result;

        if (updated_attempt.operation_id != operation_id ||
            updated_attempt.attempt_id != attempt_id ||
            updated_attempt.attempt_number != attempt_number ||
            updated_attempt.status != ExecutionStatus::PENDING)
        {
            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::INITIAL_DISPATCH_POSTCONDITION_VALIDATION,
                LifecycleState::EXECUTING,
                updated_attempt.status,
                "Initial dispatch postcondition failed: execution attempt had inconsistent identity or did not retain PENDING status.");

            return result;
        }

        // Step 6.8: Remove the barrier before invoking ActionExecutor.
        //
        // This makes the handoff one-time even if execution
        // encounters an exception or an uncertain outcome.

        const auto order_iterator = std::find(pending_barrier_order_.begin(), pending_barrier_order_.end(), operation_key);

        if (order_iterator == pending_barrier_order_.end())
        {
             recordCoordinationFailure(operation_id, attempt_id, CoordinationFailureStage::BARRIER_INVARIANT_VALIDATION, LifecycleState::EXECUTING,
                   ExecutionStatus::PENDING,
                   "Confirmed barrier is missing from its ordered index after the Operation entered EXECUTING and its attempt became PENDING.");

             return result;
        }

        pending_barrier_order_.erase(order_iterator);
        pending_pre_execution_barriers_.erase(barrier_iterator);

        // Step 6.9: Invoke the ActionExecutor.
        //
        // ActionExecutor consumes the authorization before
        // crossing the Environment Execution Port boundary.
        //
        // An exception does not establish whether the environment
        // acted. Preserve the current Operation state and fail closed.

        std::optional<execution::ExecutionResult> execution_result{};

        try
        {
            execution_result.emplace(action_executor_.execute(execution_request, execution_authorization));
        }
        catch (const std::exception& exception)
        {
            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::EXECUTION_HANDOFF_EXCEPTION,
                LifecycleState::EXECUTING,
                ExecutionStatus::PENDING,
                std::string("ActionExecutor::execute() threw an exception: ") + exception.what() +
                    ". Environment execution outcome is not established."
            );

            return result;
        }
        catch (...)
        {
            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::EXECUTION_HANDOFF_EXCEPTION,
                LifecycleState::EXECUTING,
                ExecutionStatus::PENDING,
                "ActionExecutor::execute() threw an unknown exception. "
                "Environment execution outcome is not established."
            );

            return result;
        }

        // Step 6.10: Validate the returned execution result identity.

        if (execution_result->operationId() != operation_id || execution_result->attemptId() != attempt_id)
        {
            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::EXECUTION_RESULT_IDENTITY_VALIDATION,
                LifecycleState::EXECUTING,
                ExecutionStatus::PENDING,
                "ActionExecutor returned an ExecutionResult for a different "
                "Operation or attempt. The returned result cannot be trusted."
            );

            return result;
        }

        // Validate that the executor returned a recognized outcome
        // before retaining the result.

        switch (execution_result->outcome())
        {
            case execution::ExecutionOutcome::CONFIRMED_SUCCESS:
            case execution::ExecutionOutcome::CONFIRMED_FAILURE:
            case execution::ExecutionOutcome::UNKNOWN:
            case execution::ExecutionOutcome::PENDING:
                break;

            default:
                recordCoordinationFailure(
                    operation_id,
                    attempt_id,
                    CoordinationFailureStage::EXECUTION_RESULT_OUTCOME_VALIDATION,
                    LifecycleState::EXECUTING,
                    ExecutionStatus::PENDING,
                    "ActionExecutor returned an unrecognized execution outcome."
                );

                return result;
        }

        // Preserve the valid execution result and its evidence
        // before validating or mutating Operation state.

        result.execution_results.push_back(std::move(*execution_result));

        const execution::ExecutionResult& retained_execution_result = result.execution_results.back();

        // Step 6.11: Revalidate Runtime-owned Operation state.
        //
        // A valid execution result is retained even if this
        // coordination postcondition fails.

        const auto current_attempt_result = invokeOperation([&]()
        {
            return operation->findAttempt(attempt_id);
        }, operation_id, attempt_id,
           CoordinationFailureStage::EXECUTION_HANDOFF_STATE_VALIDATION,
           LifecycleState::EXECUTING, ExecutionStatus::PENDING,
           "Operation::findAttempt() threw while validating state after execution handoff: ",
           std::nullopt);

        if (!current_attempt_result.has_value())
        {
            return result;
        }

        // The outer optional represents successful method invocation.
        // The inner optional represents whether the attempt exists.

        const bool attempt_identity_valid = current_attempt_result->has_value() &&
            current_attempt_result->value().operation_id == operation_id &&
            current_attempt_result->value().attempt_id == attempt_id &&
            current_attempt_result->value().attempt_number == attempt_number;

        const bool attempt_state_valid = attempt_identity_valid &&
            current_attempt_result->value().status == ExecutionStatus::PENDING;

        const auto current_lifecycle_state_result = invokeOperation([&]()
        {
            return operation->getLifecycleState();
        }, operation_id, attempt_id,
           CoordinationFailureStage::EXECUTION_HANDOFF_STATE_VALIDATION,
           LifecycleState::EXECUTING, ExecutionStatus::PENDING,
           "Operation::getLifecycleState() threw while validating state after execution handoff: ",
           std::nullopt);

        if (!current_lifecycle_state_result.has_value())
        {
            return result;
        }

        if (*current_lifecycle_state_result != LifecycleState::EXECUTING || !attempt_state_valid)
        {
            std::optional<ExecutionStatus> observed_attempt_status{};

            if (current_attempt_result->has_value() && attempt_identity_valid)
            {
                observed_attempt_status = current_attempt_result->value().status;
            }

            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::EXECUTION_HANDOFF_STATE_VALIDATION,
                LifecycleState::EXECUTING,
                observed_attempt_status,
                "Runtime Operation state validation failed after execution returned. "
                "The valid ExecutionResult and its evidence have been retained, "
                "but Operation state is not in the expected dispatch state."
            );

            return result;
        }

        // Step 6.12: Map the execution outcome to the
        // corresponding attempt and lifecycle transitions.

        ExecutionStatus requested_attempt_status{ExecutionStatus::PENDING};
        LifecycleState requested_lifecycle_state{LifecycleState::EXECUTING};

        switch (retained_execution_result.outcome())
        {
               case execution::ExecutionOutcome::CONFIRMED_SUCCESS:
               {
                    requested_attempt_status = ExecutionStatus::SUCCEEDED;
                    requested_lifecycle_state = LifecycleState::VERIFYING;
                    break;
               }

               case execution::ExecutionOutcome::CONFIRMED_FAILURE:
               {
                    requested_attempt_status = ExecutionStatus::FAILED;
                    requested_lifecycle_state = LifecycleState::RECOVERING;
                    break;
               }

               case execution::ExecutionOutcome::UNKNOWN:
               {
                    requested_attempt_status = ExecutionStatus::UNKNOWN;
                    requested_lifecycle_state = LifecycleState::RECONCILING;

                    // An UNKNOWN outcome means the environment's execution
                    // disposition cannot currently be established.
                    // Activate the unresolved-operation hold before proceeding.
                    activateUnresolvedOperationHold(operation_id, attempt_id);
                    break;
               }

               case execution::ExecutionOutcome::PENDING:
               {
                  // No authoritative execution outcome is available.
                  // Preserve the Attempt as PENDING.
                  // Move the Operation to RECONCILING.
                  // Actual reconciliation is deferred.

                  LifecycleAuthorization pending_lifecycle_authorization{
                      operation_id,
                      LifecycleState::EXECUTING,
                      LifecycleState::RECONCILING
                  };

                   const auto pending_lifecycle_update = invokeOperation([&]()
                   {
                       return operation->tryTransitionLifecycleState(
                           pending_lifecycle_authorization);
                   }, operation_id, attempt_id,
                      CoordinationFailureStage::EXECUTION_RESULT_LIFECYCLE_TRANSITION,
                      LifecycleState::EXECUTING, ExecutionStatus::PENDING,
                      "Operation::tryTransitionLifecycleState() threw while processing a PENDING execution result: ",
                      std::nullopt);

                   if (!pending_lifecycle_update.has_value())
                   {
                       return result;
                   }

                   if (*pending_lifecycle_update != LifecycleTransitionResult::TRANSITIONED)
                   {
                       recordCoordinationFailure(
                           operation_id,
                           attempt_id,
                           CoordinationFailureStage::EXECUTION_RESULT_LIFECYCLE_TRANSITION,
                           LifecycleState::EXECUTING,
                           ExecutionStatus::PENDING,
                           "Operation lifecycle transition from EXECUTING to RECONCILING failed after a PENDING execution result was retained.");

                       return result;
                   }

                   const auto pending_lifecycle_state_result = invokeOperation([&]()
                   {
                       return operation->getLifecycleState();
                   }, operation_id, attempt_id,
                      CoordinationFailureStage::EXECUTION_RESULT_POSTCONDITION_VALIDATION,
                      LifecycleState::RECONCILING, ExecutionStatus::PENDING,
                      "Operation::getLifecycleState() threw while validating the PENDING execution postcondition: ",
                      std::nullopt);

                   if (!pending_lifecycle_state_result.has_value())
                   {
                       return result;
                   }

                   if (*pending_lifecycle_state_result != LifecycleState::RECONCILING)
                   {
                       recordCoordinationFailure(
                           operation_id,
                           attempt_id,
                           CoordinationFailureStage::EXECUTION_RESULT_POSTCONDITION_VALIDATION,
                           LifecycleState::RECONCILING,
                           ExecutionStatus::PENDING,
                           "PENDING execution postcondition failed: Operation did not retain the RECONCILING lifecycle state.");

                       return result;
                   }

                   const auto pending_attempt_result = invokeOperation([&]()
                   {
                       return operation->findAttempt(attempt_id);
                   }, operation_id, attempt_id,
                      CoordinationFailureStage::EXECUTION_RESULT_POSTCONDITION_VALIDATION,
                      LifecycleState::RECONCILING, ExecutionStatus::PENDING,
                      "Operation::findAttempt() threw while validating the PENDING execution postcondition: ",
                      std::nullopt);

                   if (!pending_attempt_result.has_value())
                   {
                       return result;
                   }

                   // The outer optional represents successful method invocation.
                   // The inner optional represents whether the attempt exists.

                   if (!pending_attempt_result->has_value())
                   {
                       recordCoordinationFailure(
                           operation_id,
                           attempt_id,
                           CoordinationFailureStage::EXECUTION_RESULT_POSTCONDITION_VALIDATION,
                           LifecycleState::RECONCILING,
                           std::nullopt,
                           "PENDING execution postcondition failed: Attempt was missing.");

                       return result;
                   }

                   const ExecutionAttemptSnapshot& pending_attempt = **pending_attempt_result;

                   if (pending_attempt.operation_id != operation_id ||
                       pending_attempt.attempt_id != attempt_id ||
                       pending_attempt.attempt_number != attempt_number ||
                       pending_attempt.status != ExecutionStatus::PENDING)
                   {
                       recordCoordinationFailure(
                           operation_id,
                           attempt_id,
                           CoordinationFailureStage::EXECUTION_RESULT_POSTCONDITION_VALIDATION,
                           LifecycleState::RECONCILING,
                           pending_attempt.status,
                           "PENDING execution postcondition failed: Attempt had inconsistent identity or did not retain PENDING status.");

                       return result;
                   }

                   // Retain the exact attempt that requires reconciliation.
                   // Query accounting remains cumulative across this Operation's attempts.
                   if (retained_execution_result.outcome() == execution::ExecutionOutcome::PENDING ||
                       retained_execution_result.outcome() == execution::ExecutionOutcome::UNKNOWN)
                   {
                       if (!retainReconciliationTarget(
                             operation_id,
                             attempt_id,
                             LifecycleState::RECONCILING,
                             requested_attempt_status))
                       {
                          return result;
                       }
                    }

                  continue;
               }

                default:
                {
                    recordCoordinationFailure(operation_id, attempt_id, CoordinationFailureStage::EXECUTION_RESULT_OUTCOME_VALIDATION, LifecycleState::EXECUTING,
                    ExecutionStatus::PENDING, "Execution outcome became invalid during outcome-to-state mapping.");

                    return result;
                }
           }

        // Step 6.13: Issue separate Runtime-owned authorizations.
        //
        // RuntimeController remains the sole authority for both
        // the attempt-status update and lifecycle transition.

        AttemptStatusUpdateAuthorization result_attempt_authorization{operation_id, attempt_id, ExecutionStatus::PENDING, requested_attempt_status};

        LifecycleAuthorization result_lifecycle_authorization{operation_id, LifecycleState::EXECUTING, requested_lifecycle_state};

        // Step 6.14: Update the attempt first.

                const auto result_attempt_update = invokeOperation([&]()
        {
            return operation->tryUpdateAttemptStatus(
                result_attempt_authorization);
        }, operation_id, attempt_id,
           CoordinationFailureStage::EXECUTION_RESULT_ATTEMPT_STATUS_UPDATE,
           LifecycleState::EXECUTING, ExecutionStatus::PENDING,
           "Operation::tryUpdateAttemptStatus() threw while applying the confirmed execution result: ",
           std::nullopt);

        if (!result_attempt_update.has_value())
        {
            return result;
        }

        if (*result_attempt_update != AttemptUpdateResult::UPDATED)
        {
            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::EXECUTION_RESULT_ATTEMPT_STATUS_UPDATE,
                LifecycleState::EXECUTING,
                std::nullopt,
                "Runtime could not update the execution attempt from PENDING to the status requested by the confirmed execution outcome.");

            return result;
        }

        // Step 6.15: Update the Operation lifecycle second.

        const auto result_lifecycle_update = invokeOperation([&]()
        {
            return operation->tryTransitionLifecycleState(
                result_lifecycle_authorization);
        }, operation_id, attempt_id,
           CoordinationFailureStage::EXECUTION_RESULT_LIFECYCLE_TRANSITION,
           LifecycleState::EXECUTING, requested_attempt_status,
           "Operation::tryTransitionLifecycleState() threw while applying the confirmed execution result: ",
           std::nullopt);

        if (!result_lifecycle_update.has_value())
        {
            return result;
        }

        if (*result_lifecycle_update != LifecycleTransitionResult::TRANSITIONED)
        {
            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::EXECUTION_RESULT_LIFECYCLE_TRANSITION,
                LifecycleState::EXECUTING,
                requested_attempt_status,
                "Operation lifecycle transition from EXECUTING failed after the execution attempt status was successfully updated.");

            return result;
        }

        // Step 6.16: Verify both resulting states.

        const auto result_lifecycle_state = invokeOperation([&]()
        {
           return operation->getLifecycleState();
        }, operation_id, attempt_id,
           CoordinationFailureStage::EXECUTION_RESULT_POSTCONDITION_VALIDATION,
           requested_lifecycle_state, requested_attempt_status,
           "Operation::getLifecycleState() threw while validating the execution-result postcondition: ",
           std::nullopt);

        if (!result_lifecycle_state.has_value())
        {
            return result;
        }

        if (*result_lifecycle_state != requested_lifecycle_state)
        {
            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::EXECUTION_RESULT_POSTCONDITION_VALIDATION,
                requested_lifecycle_state,
                requested_attempt_status,
                "Execution-result postcondition failed: Operation did not retain the lifecycle state requested for the execution outcome.");

            return result;
        }

        const auto verified_attempt_result = invokeOperation([&]()
        {
            return operation->findAttempt(attempt_id);
        }, operation_id, attempt_id,
           CoordinationFailureStage::EXECUTION_RESULT_POSTCONDITION_VALIDATION,
           requested_lifecycle_state, std::nullopt,
           "Operation::findAttempt() threw while validating the execution-result postcondition: ",
           std::nullopt);

        if (!verified_attempt_result.has_value())
        {
            return result;
        }

        // The outer optional represents successful method invocation.
        // The inner optional represents whether the attempt exists.

        if (!verified_attempt_result->has_value())
        {
            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::EXECUTION_RESULT_POSTCONDITION_VALIDATION,
                requested_lifecycle_state,
                std::nullopt,
                "Execution-result postcondition failed: Attempt was missing.");

            return result;
        }

        const ExecutionAttemptSnapshot& verified_attempt = **verified_attempt_result;

        if (verified_attempt.operation_id != operation_id ||
            verified_attempt.attempt_id != attempt_id ||
            verified_attempt.attempt_number != attempt_number ||
            verified_attempt.status != requested_attempt_status)
        {
            recordCoordinationFailure(
                operation_id,
                attempt_id,
                CoordinationFailureStage::EXECUTION_RESULT_POSTCONDITION_VALIDATION,
                requested_lifecycle_state,
                verified_attempt.status,
                "Execution-result postcondition failed: Attempt had inconsistent identity or did not retain the requested execution status.");

            return result;
        }

        // Track the exact attempt requiring reconciliation after
        // an UNKNOWN execution outcome has been retained and validated.
        if (retained_execution_result.outcome() == execution::ExecutionOutcome::UNKNOWN)
        {
           if (!retainReconciliationTarget(
                   operation_id,
                   attempt_id,
                   LifecycleState::RECONCILING,
                   ExecutionStatus::UNKNOWN))
           {
             return result;
           }
        }

        // Step 6.17: Verify confirmed execution success.
        //
        // Use the shared verification processor for both normal
        // execution and reconciliation-confirmed execution success.

        if (retained_execution_result.outcome() == execution::ExecutionOutcome::CONFIRMED_SUCCESS)
        {
            const auto verification_outcome = processConfirmedSuccessVerification(
                operation,
                operation_id,
                attempt_id,
                attempt_number,
                retained_execution_result,
                std::nullopt
            );

            if (!verification_outcome.has_value())
            {
                return result;
            }

            if (*verification_outcome == verification::VerificationOutcome::MISMATCH)
            {
                 const auto mismatch_result = processMismatchRecovery(
                                    operation,
                                    operation_id,
                                    attempt_id,
                                    attempt_number,
                                    retained_execution_result,
                                    false);

                 if (mismatch_result == MismatchRecoveryProcessingResult::COORDINATION_FAILURE)
                 {
                     return result;
                 }
             }
        }
         else if (retained_execution_result.outcome() == execution::ExecutionOutcome::CONFIRMED_FAILURE)
         {
             // Execution was conclusively unsuccessful.
             // Verification is therefore NOT_APPLICABLE, not MISMATCH.

             VerificationStatusUpdateAuthorization verification_authorization{
                         operation_id,
                         attempt_id,
                         std::nullopt,
                         verification::VerificationOutcome::NOT_APPLICABLE
             };

             const auto verification_update = invokeOperation([&]()
             {
                 return operation->tryUpdateVerificationOutcome(verification_authorization);
                 }, operation_id, attempt_id, CoordinationFailureStage::EXECUTION_RESULT_POSTCONDITION_VALIDATION, LifecycleState::RECOVERING,
                 ExecutionStatus::FAILED, "Verification outcome update threw while processing CONFIRMED_FAILURE: ", std::nullopt);

             if (!verification_update.has_value())
             {
                 return result;
             }

             if (*verification_update != VerificationOutcomeUpdateResult::UPDATED)
             {
                recordCoordinationFailure(
                      operation_id,
                      attempt_id,
                      CoordinationFailureStage::EXECUTION_RESULT_POSTCONDITION_VALIDATION,
                      LifecycleState::RECOVERING,
                      ExecutionStatus::FAILED,
                      "Runtime could not set the failed Attempt verification outcome to NOT_APPLICABLE.");

                return result;
             }

             // Validate the exact Attempt and both retained outcomes.
             const auto finalized_attempt_result = invokeOperation([&]()
             {
                return operation->findAttempt(attempt_id);
             }, operation_id, attempt_id, CoordinationFailureStage::EXECUTION_RESULT_POSTCONDITION_VALIDATION, LifecycleState::RECOVERING, ExecutionStatus::FAILED,
             "Attempt lookup threw after retaining NOT_APPLICABLE: ", verification::VerificationOutcome::NOT_APPLICABLE);

             if (!finalized_attempt_result.has_value())
             {
                return result;
             }

             if (!finalized_attempt_result->has_value())
             {
                recordCoordinationFailure(
                 operation_id,
                 attempt_id,
                 CoordinationFailureStage::EXECUTION_RESULT_POSTCONDITION_VALIDATION,
                 LifecycleState::RECOVERING,
                 std::nullopt,
                 "Confirmed-failure postcondition failed: Attempt was missing.",
                 verification::VerificationOutcome::NOT_APPLICABLE);

                 return result;
             }

             const ExecutionAttemptSnapshot& finalized_attempt = **finalized_attempt_result;

             if (finalized_attempt.operation_id != operation_id ||
                 finalized_attempt.attempt_id != attempt_id ||
                 finalized_attempt.attempt_number != attempt_number ||
                 finalized_attempt.status != ExecutionStatus::FAILED ||
                 !finalized_attempt.verification_outcome.has_value() ||
                 *finalized_attempt.verification_outcome != verification::VerificationOutcome::NOT_APPLICABLE)
            {
                 recordCoordinationFailure(
                      operation_id,
                      attempt_id,
                      CoordinationFailureStage::EXECUTION_RESULT_POSTCONDITION_VALIDATION,
                      LifecycleState::RECOVERING,
                      finalized_attempt.status,
                      "Confirmed-failure postcondition failed: Attempt identity, FAILED status, or NOT_APPLICABLE outcome was inconsistent.",
                      finalized_attempt.verification_outcome);

                return result;
           }

           // Evaluate recovery, prepare a retry or finalize the Operation.
           // The shared helper also retains the pre-execution barrier for
           // an approved retry. It does not execute that retry.
           const ConfirmedFailureRecoveryResult recovery_result = processConfirmedExecutionFailureRecovery(
                          operation,
                          operation_id,
                          attempt_id,
                          attempt_number,
                          retained_execution_result,
                          CoordinationFailureStage::EXECUTION_RESULT_POSTCONDITION_VALIDATION);

           if (recovery_result == ConfirmedFailureRecoveryResult::COORDINATION_FAILURE)
           {
              return result;
           }
        }

       }
       return result;
  }

 void RuntimeController::advanceExecutorHealthRestriction(const RestrictionEventTransactionResolutionResult& resolution) noexcept
    {
         auto failClosed = [&](ExecutorHealthRestrictionState failure_state, const char* reason) noexcept
         {
              executor_health_restriction_state_ = failure_state;
              executor_health_dispatch_blocked_ = true;

              try
              {
                   (void)activateRuntimeCoordinationHold(reason);
              }
              catch (...)
              {
                    runtime_coordination_hold_active_ = true;
              }
          };

          try
          {
              if (!executor_health_restriction_id_.has_value())
              {
                  if (executor_health_restriction_state_ == ExecutorHealthRestrictionState::REGISTRATION_PENDING)
                  {
                     failClosed(ExecutorHealthRestrictionState::REGISTRATION_FAILED, "Pending executor-health registration has no retained restriction ID.");
                  }
                  else if (executor_health_restriction_state_ == ExecutorHealthRestrictionState::RELEASE_PENDING)
                  {
                     failClosed(ExecutorHealthRestrictionState::RELEASE_FAILED, "Pending executor-health release has no retained restriction ID.");
                  }

                  return;
              }

              const RestrictionId& restriction_id = executor_health_restriction_id_.value();

              const auto unresolved_iterator = std::find_if(resolution.unresolved_transactions.begin(), resolution.unresolved_transactions.end(),
              [&](const RestrictionEventTransactionResolution& transaction)
              {
                   return transaction.restriction_id == restriction_id;
              }
           );

           const bool transaction_unresolved = unresolved_iterator != resolution.unresolved_transactions.end();

           const auto is_waiting_issue = [&]()
           {
               if (!transaction_unresolved)
               {
                   return false;
               }

               switch (unresolved_iterator->issue)
               {
                    case RestrictionEventTransactionIssue::PENDING:
                    case RestrictionEventTransactionIssue::OUTCOME_UNKNOWN:
                    case RestrictionEventTransactionIssue::EVENT_NOT_FOUND:
                         return true;

                    default:
                        return false;
               }
            };

            const auto is_terminal_issue = [&]()
            {
               if (!transaction_unresolved)
               {
                   return false;
               }

               switch (unresolved_iterator->issue)
               {
                    case RestrictionEventTransactionIssue::TERMINAL_FAILURE:
                    case RestrictionEventTransactionIssue::STATE_CONFLICT:
                    case RestrictionEventTransactionIssue::SUBMISSION_FAILED:
                    case RestrictionEventTransactionIssue::INVALID_EVENT:
                    case RestrictionEventTransactionIssue::EVENT_ID_CONFLICT:
                          return true;

                    default:
                         return false;
               }
            };

            // Resolve a previously pending registration.
            if (executor_health_restriction_state_ == ExecutorHealthRestrictionState::REGISTRATION_PENDING)
            {
                if (is_waiting_issue())
                {
                    // Keep the local block. The original transaction
                    // remains unresolved; do not submit another one.
                    return;
                }

                if (is_terminal_issue())
                {
                    failClosed(ExecutorHealthRestrictionState::REGISTRATION_FAILED, "Executor-health registration transaction failed.");

                    return;
                }

                if (transaction_unresolved)
                {
                    failClosed(ExecutorHealthRestrictionState::REGISTRATION_FAILED, "Executor-health registration returned an unrecognized transaction issue.");

                    return;
                }

                const auto restriction = restriction_registry_.getRestriction(restriction_id);

                if (!restriction.has_value() ||
                    restriction->restriction_id != restriction_id ||
                    restriction->restriction_type != RestrictionType::EXECUTOR_HEALTH ||
                    restriction->status != RestrictionStatus::ACTIVE ||
                    restriction->expires_at.has_value() ||
                    restriction->version != 1U)
                {
                    failClosed( ExecutorHealthRestrictionState::REGISTRATION_FAILED,"Pending executor-health registration could not be confirmed.");

                    return;
                }

                 executor_health_restriction_state_ = ExecutorHealthRestrictionState::ACTIVE;

                return;
            }

           // Resolve a previously pending release.
           if (executor_health_restriction_state_ == ExecutorHealthRestrictionState::RELEASE_PENDING)
           {
               if (!executor_health_release_expected_version_.has_value())
               {
                    failClosed(ExecutorHealthRestrictionState::RELEASE_FAILED, "Pending executor-health release has no retained Registry version.");

                     return;
                }

                const std::uint64_t expected_version = executor_health_release_expected_version_.value();

                if (expected_version == std::numeric_limits<std::uint64_t>::max())
                {
                     failClosed(ExecutorHealthRestrictionState::RELEASE_FAILED, "Executor-health release retained an exhausted Registry version.");

                     return;
                }

                if (is_waiting_issue())
                {
                     return;
                }

                if (is_terminal_issue() || transaction_unresolved)
                {
                    failClosed(ExecutorHealthRestrictionState::RELEASE_FAILED, "Executor-health release transaction could not be confirmed.");

                    return;
                }

                const auto restriction = restriction_registry_.getRestriction(restriction_id);

                if (!restriction.has_value() ||
                    restriction->restriction_id != restriction_id ||
                    restriction->restriction_type != RestrictionType::EXECUTOR_HEALTH ||
                    restriction->status != RestrictionStatus::RELEASED ||
                    restriction->expires_at.has_value() ||
                    restriction->version != expected_version + 1U)
                {
                    failClosed(ExecutorHealthRestrictionState::RELEASE_FAILED, "Pending executor-health release failed final Registry verification.");

                    return;
                }

                // Registry release is now confirmed.
                // Retire the local restriction state, but retain the
                // dispatch block until the next health observation.
                executor_health_release_expected_version_.reset();
                executor_health_cooldown_until_.reset();
                executor_health_restriction_id_.reset();
                consecutive_unhealthy_executor_observations_ = 0;

                executor_health_restriction_state_ = ExecutorHealthRestrictionState::INACTIVE;

                executor_health_dispatch_blocked_ = true;

                return;
            }
        }
        catch (...)
        {
            const bool release_was_pending = executor_health_restriction_state_ == ExecutorHealthRestrictionState::RELEASE_PENDING;

            failClosed(release_was_pending ? ExecutorHealthRestrictionState::RELEASE_FAILED : ExecutorHealthRestrictionState::REGISTRATION_FAILED,
            "Exception while resolving an executor-health Registry transaction.");
        }
    }

} // namespace runtime
