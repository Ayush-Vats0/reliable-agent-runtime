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
#include <string>
#include <optional>
#include <utility>
#include <stdexcept>
#include <unordered_set>
#include <variant>
#include <algorithm>
#include <cstdint>
#include <type_traits>

namespace runtime
{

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
    const recovery::ReconciliationConfiguration& reconciliation_configuration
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
      reconciliation_coordinator_(reconciliation_configuration, action_executor_, clock_)
{
    if (!environment_integration_)
    {
        throw environment::EnvironmentIntegrationConfigurationError("RuntimeController requires a configured EnvironmentIntegration.");
    }

    if (!action_executor_.isBoundTo(environment_integration_->executionPort()))
    {
        throw environment::EnvironmentIntegrationConfigurationError("ActionExecutor is not bound to the EnvironmentIntegration execution port.");
    }
}

std::optional<OperationSnapshot> RuntimeController::getOperationResult(const OperationId& operation_id) const
{
    return operation_registry_.getOperationSnapshot(operation_id);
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

    if (runtime_coordination_hold_active_)
    {
        result.status = ActionProcessingStatus::ADMISSION_HOLD;

        result.reason_codes.push_back("RUNTIME_COORDINATION_HOLD_ACTIVE");

        return result;
    }

    if (unresolved_operation_hold_active_)
    {
       result.status = ActionProcessingStatus::ADMISSION_HOLD;

       result.reason_codes.push_back("UNRESOLVED_OPERATION_HOLD_ACTIVE");

       return result;
    }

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

               case AttemptCreationResult::OPERATION_NOT_VALIDATING:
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

    // Step 4: Refresh completion states for pending barriers.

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

    // Step 3.2: Propagate terminal pre-execution append failures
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

        const OperationId& operation_id = event_payload->operation_id;
        const AttemptId& attempt_id = event_payload->attempt_id;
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

        if (*attempt_count_result != 1)
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                observed_lifecycle_state,
                std::nullopt,
                "Terminal pre-execution barrier does not reference an Operation with exactly one attempt.");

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
            attempt_snapshot.attempt_number != 1 ||
            attempt_snapshot.status != ExecutionStatus::NOT_STARTED)
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                observed_lifecycle_state,
                attempt_snapshot.status,
                "Initial attempt does not match its terminal pre-execution barrier.");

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
    // Step 6: Process confirmed barriers in deterministic order.
    //
    // Each confirmed barrier is a one-time handoff.
    // Once handed off, it is removed from both Runtime-owned
    // containers and cannot authorize another dispatch.

    for (const std::string& operation_key : confirmed_operation_keys)
    {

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

        const OperationId& operation_id = event_payload->operation_id;
        const AttemptId& attempt_id = event_payload->attempt_id;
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

        if (*attempt_count_result != 1)
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                LifecycleState::READY,
                std::nullopt,
                "Initial execution requires exactly one registered attempt.");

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
            attempt_snapshot.attempt_number != 1 ||
            attempt_snapshot.status != ExecutionStatus::NOT_STARTED)
        {
            recordBarrierInvariantFailure(
                operation_id,
                attempt_id,
                LifecycleState::READY,
                attempt_snapshot.status,
                "Initial execution attempt does not match its confirmed barrier.");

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
        // Execution success is not equivalent to expected-outcome
        // success. The EnvironmentVerifier evaluates the evidence.

        if (retained_execution_result.outcome() == execution::ExecutionOutcome::CONFIRMED_SUCCESS)
        {
            // Confirm the lifecycle precondition before verification.

            const auto verification_lifecycle_state_result = invokeOperation([&]()
            {
               return operation->getLifecycleState();
            }, operation_id, attempt_id,
               CoordinationFailureStage::VERIFICATION_PRECONDITION_VALIDATION,
               LifecycleState::VERIFYING, ExecutionStatus::SUCCEEDED,
               "Operation::getLifecycleState() threw while validating the verification precondition: ",
               std::nullopt);

            if (!verification_lifecycle_state_result.has_value())
            {
                return result;
            }

            if (*verification_lifecycle_state_result != LifecycleState::VERIFYING)
            {
                recordCoordinationFailure(
                    operation_id,
                    attempt_id,
                    CoordinationFailureStage::VERIFICATION_PRECONDITION_VALIDATION,
                    LifecycleState::VERIFYING,
                    ExecutionStatus::SUCCEEDED,
                    "Verification precondition failed: Operation was not in VERIFYING before verification processing.");

                return result;
            }

            // Retrieve the Operation-owned validated expected outcome.

            const auto expected_outcome_result = invokeOperation([&]()
            {
               return operation->getValidatedExpectedOutcome();
            }, operation_id, attempt_id,
               CoordinationFailureStage::VERIFICATION_PRECONDITION_VALIDATION,
               LifecycleState::VERIFYING, ExecutionStatus::SUCCEEDED,
               "Operation::getValidatedExpectedOutcome() threw while preparing verification: ",
               std::nullopt);

            if (!expected_outcome_result.has_value())
            {
                return result;
            }

            // invokeOperation copies the shared_ptr into its result.
            const auto expected_outcome = *expected_outcome_result;

            if (!expected_outcome)
            {
                recordCoordinationFailure(
                    operation_id,
                    attempt_id,
                    CoordinationFailureStage::VERIFICATION_PRECONDITION_VALIDATION,
                    LifecycleState::VERIFYING,
                    ExecutionStatus::SUCCEEDED,
                    "Verification precondition failed: Operation has no validated expected outcome.");

                return result;
            }

            // EnvironmentVerifier evaluates evidence only.
            // Its exceptions remain verification ERROR outcomes.
            // They do not change the confirmed execution status.

            auto verification_result = [&]() -> verification::VerificationResult
            {
                try
                {
                    return environment_integration_->verifier().verify(
                        retained_execution_result.operationId(),
                        retained_execution_result.attemptId(),
                        *expected_outcome,
                        retained_execution_result.evidence());
                }
                catch (...)
                {
                    return verification::VerificationResult{
                        retained_execution_result.operationId(),
                        retained_execution_result.attemptId(),
                        verification::VerificationOutcome::ERROR
                    };
                }
            }();

            // Validate the verifier's returned identity.

            if (verification_result.operationId() != retained_execution_result.operationId() ||
                verification_result.attemptId() != retained_execution_result.attemptId())
            {
                recordCoordinationFailure(
                    operation_id,
                    attempt_id,
                    CoordinationFailureStage::VERIFICATION_OUTCOME_POSTCONDITION_VALIDATION,
                    LifecycleState::VERIFYING,
                    ExecutionStatus::SUCCEEDED,
                    "Verifier identity validation failed: returned VerificationResult belongs to a different Operation or Attempt.");

                return result;
            }

            // Determine the lifecycle disposition.
            // Recovery and Reconciliation remain deferred components.
            // Only MATCH produces a lifecycle transition here.

            LifecycleState requested_verification_state{LifecycleState::VERIFYING};
            bool requires_lifecycle_transition{false};

            switch (verification_result.outcome())
            {
                case verification::VerificationOutcome::MATCH:
                {
                    requested_verification_state = LifecycleState::COMPLETED;
                    requires_lifecycle_transition = true;
                    break;
                }

                case verification::VerificationOutcome::MISMATCH:
                {
                    break;
                }

                case verification::VerificationOutcome::UNABLE_TO_VERIFY:
                {
                    break;
                }

                case verification::VerificationOutcome::ERROR:
                {
                    break;
                }

                case verification::VerificationOutcome::NOT_APPLICABLE:
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::VERIFICATION_OUTCOME_POSTCONDITION_VALIDATION,
                        LifecycleState::VERIFYING,
                        ExecutionStatus::SUCCEEDED,
                        "Verifier contract violation: NOT_APPLICABLE was returned for a confirmed successful execution.");

                    return result;
                }

                default:
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::VERIFICATION_OUTCOME_POSTCONDITION_VALIDATION,
                        LifecycleState::VERIFYING,
                        ExecutionStatus::SUCCEEDED,
                        "Verifier contract violation: an invalid verification outcome was returned.");

                    return result;
                }
            }

            // Preserve the verification result before further Operation mutations.

            result.verification_results.push_back(std::move(verification_result));

            const verification::VerificationResult& retained_verification_result = result.verification_results.back();

            // Retrieve the attempt before updating its verification outcome.

            const auto verification_attempt_result = invokeOperation([&]()
            {
               return operation->findAttempt(attempt_id);
            }, operation_id, attempt_id,
               CoordinationFailureStage::VERIFICATION_OUTCOME_UPDATE,
               LifecycleState::VERIFYING, ExecutionStatus::SUCCEEDED,
               "Operation::findAttempt() threw while preparing verification-result retention: ",
               retained_verification_result.outcome());

            if (!verification_attempt_result.has_value())
            {
                return result;
            }

            // The outer optional represents successful method invocation.
            // The inner optional represents whether the attempt exists.

            if (!verification_attempt_result->has_value())
            {
                recordCoordinationFailure(
                    operation_id,
                    attempt_id,
                    CoordinationFailureStage::VERIFICATION_OUTCOME_UPDATE,
                    LifecycleState::VERIFYING,
                    ExecutionStatus::SUCCEEDED,
                    "Operation could not locate its attempt during verification-result retention.",
                    retained_verification_result.outcome());

                return result;
            }

            const ExecutionAttemptSnapshot& verification_attempt = **verification_attempt_result;

            if (verification_attempt.operation_id != operation_id ||
                verification_attempt.attempt_id != attempt_id ||
                verification_attempt.attempt_number != attempt_number ||
                verification_attempt.status != ExecutionStatus::SUCCEEDED)
            {
                recordCoordinationFailure(
                    operation_id,
                    attempt_id,
                    CoordinationFailureStage::VERIFICATION_OUTCOME_UPDATE,
                    LifecycleState::VERIFYING,
                    verification_attempt.status,
                    "Operation returned an inconsistent attempt snapshot during verification-result retention.",
                    retained_verification_result.outcome());

                return result;
            }

            // RuntimeController issues the authorization.
            // Operation validates and consumes it.
            // ExecutionAttempt owns the retained verification outcome.

            VerificationStatusUpdateAuthorization verification_authorization{
                operation_id,
                attempt_id,
                verification_attempt.verification_outcome,
                retained_verification_result.outcome()
            };

            const auto verification_update_result = invokeOperation([&]()
            {
                return operation->tryUpdateVerificationOutcome(verification_authorization);
            }, operation_id, attempt_id,
               CoordinationFailureStage::VERIFICATION_OUTCOME_UPDATE,
               LifecycleState::VERIFYING, ExecutionStatus::SUCCEEDED,
               "Operation::tryUpdateVerificationOutcome() threw while retaining the verification result: ",
               retained_verification_result.outcome());

            if (!verification_update_result.has_value())
            {
                return result;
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

                return result;
            }

            // Verify the retained value through a detached attempt snapshot.

            const auto updated_verification_attempt_result = invokeOperation([&]()
            {
                return operation->findAttempt(attempt_id);
            }, operation_id, attempt_id,
               CoordinationFailureStage::VERIFICATION_OUTCOME_POSTCONDITION_VALIDATION,
               LifecycleState::VERIFYING, ExecutionStatus::SUCCEEDED,
               "Operation::findAttempt() threw while validating the retained verification outcome: ",
               retained_verification_result.outcome());

            if (!updated_verification_attempt_result.has_value())
            {
                return result;
            }

            if (!updated_verification_attempt_result->has_value())
            {
                recordCoordinationFailure(
                    operation_id,
                    attempt_id,
                    CoordinationFailureStage::VERIFICATION_OUTCOME_POSTCONDITION_VALIDATION,
                    LifecycleState::VERIFYING,
                    std::nullopt,
                    "Verification postcondition failed: Attempt was missing after the verification outcome update.",
                    retained_verification_result.outcome());

                return result;
            }

            const ExecutionAttemptSnapshot& updated_verification_attempt = **updated_verification_attempt_result;

            if (updated_verification_attempt.operation_id != operation_id ||
                updated_verification_attempt.attempt_id != attempt_id ||
                updated_verification_attempt.attempt_number != attempt_number ||
                updated_verification_attempt.status != ExecutionStatus::SUCCEEDED ||
                updated_verification_attempt.verification_outcome != retained_verification_result.outcome())
            {
                recordCoordinationFailure(
                    operation_id,
                    attempt_id,
                    CoordinationFailureStage::VERIFICATION_OUTCOME_POSTCONDITION_VALIDATION,
                    LifecycleState::VERIFYING,
                    updated_verification_attempt.status,
                    "Verification postcondition failed: Attempt was inconsistent or did not retain the requested verification outcome.",
                    retained_verification_result.outcome());

                return result;
            }

            // UNABLE_TO_VERIFY and ERROR require bounded reconciliation.
            // The execution status remains SUCCEEDED; only the Operation
            // lifecycle changes to RECONCILING.
            if (retained_verification_result.outcome() == verification::VerificationOutcome::UNABLE_TO_VERIFY ||
                retained_verification_result.outcome() == verification::VerificationOutcome::ERROR)
            {
               LifecycleAuthorization reconciliation_lifecycle_authorization{
                     operation_id,
                     LifecycleState::VERIFYING,
                     LifecycleState::RECONCILING
            };

            const auto reconciliation_lifecycle_update = invokeOperation([&]()
            {
               return operation->tryTransitionLifecycleState(reconciliation_lifecycle_authorization);
            }, operation_id, attempt_id,
               CoordinationFailureStage::VERIFICATION_RESULT_LIFECYCLE_TRANSITION,
               LifecycleState::VERIFYING, ExecutionStatus::SUCCEEDED,
               "Operation::tryTransitionLifecycleState() threw while entering RECONCILING after verification could not establish the expected outcome: ",
               retained_verification_result.outcome());

            if (!reconciliation_lifecycle_update.has_value())
            {
                return result;
            }

            if (*reconciliation_lifecycle_update != LifecycleTransitionResult::TRANSITIONED)
            {
                recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::VERIFICATION_RESULT_LIFECYCLE_TRANSITION,
                        LifecycleState::VERIFYING,
                        ExecutionStatus::SUCCEEDED,
                        "Operation lifecycle transition from VERIFYING to RECONCILING failed after verification returned UNABLE_TO_VERIFY or ERROR.",
                        retained_verification_result.outcome());

               return result;
           }

           const auto reconciliation_lifecycle_state = invokeOperation([&]()
           {
               return operation->getLifecycleState();
           }, operation_id, attempt_id,
              CoordinationFailureStage::VERIFICATION_RESULT_LIFECYCLE_TRANSITION,
              LifecycleState::RECONCILING, ExecutionStatus::SUCCEEDED,
              "Operation::getLifecycleState() threw while validating the verification-reconciliation lifecycle postcondition: ",
              retained_verification_result.outcome());

           if (!reconciliation_lifecycle_state.has_value())
           {
               return result;
           }

           if (*reconciliation_lifecycle_state != LifecycleState::RECONCILING)
           {
               recordCoordinationFailure(
                      operation_id,
                      attempt_id,
                      CoordinationFailureStage::VERIFICATION_RESULT_LIFECYCLE_TRANSITION,
                      LifecycleState::RECONCILING,
                      ExecutionStatus::SUCCEEDED,
                     "Verification-reconciliation postcondition failed: Operation did not retain RECONCILING.",
                      retained_verification_result.outcome());

              return result;
           }

           if (!retainReconciliationTarget(
                     operation_id,
                     attempt_id,
                     LifecycleState::RECONCILING,
                     ExecutionStatus::SUCCEEDED,
                     retained_verification_result.outcome()))
           {
              return result;
           }
       }

           // Only MATCH authorizes VERIFYING -> COMPLETED.

            if (requires_lifecycle_transition)
            {
                LifecycleAuthorization verification_lifecycle_authorization{
                    operation_id,
                    LifecycleState::VERIFYING,
                    requested_verification_state
                };

                const auto verification_transition_result = invokeOperation([&]()
                {
                    return operation->tryTransitionLifecycleState(verification_lifecycle_authorization);
                }, operation_id, attempt_id,
                   CoordinationFailureStage::VERIFICATION_RESULT_LIFECYCLE_TRANSITION,
                   LifecycleState::VERIFYING, ExecutionStatus::SUCCEEDED,
                   "Operation::tryTransitionLifecycleState() threw while completing a MATCH verification: ",
                   retained_verification_result.outcome());

                if (!verification_transition_result.has_value())
                {
                    return result;
                }

                if (*verification_transition_result != LifecycleTransitionResult::TRANSITIONED)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::VERIFICATION_RESULT_LIFECYCLE_TRANSITION,
                        LifecycleState::VERIFYING,
                        ExecutionStatus::SUCCEEDED,
                        "Operation lifecycle transition failed during verification-result processing.",
                        retained_verification_result.outcome());

                    return result;
                }

                const auto final_verification_lifecycle_state_result = invokeOperation([&]()
                {
                    return operation->getLifecycleState();
                }, operation_id, attempt_id,
                   CoordinationFailureStage::VERIFICATION_RESULT_LIFECYCLE_TRANSITION,
                   requested_verification_state, ExecutionStatus::SUCCEEDED,
                   "Operation::getLifecycleState() threw while validating the MATCH verification lifecycle postcondition: ",
                   retained_verification_result.outcome());

                if (!final_verification_lifecycle_state_result.has_value())
                {
                    return result;
                }

                if (*final_verification_lifecycle_state_result != requested_verification_state)
                {
                    recordCoordinationFailure(
                        operation_id,
                        attempt_id,
                        CoordinationFailureStage::VERIFICATION_RESULT_LIFECYCLE_TRANSITION,
                        requested_verification_state,
                        ExecutionStatus::SUCCEEDED,
                        "Operation did not retain the requested COMPLETED lifecycle state after MATCH verification.",
                        retained_verification_result.outcome());

                    return result;
                }
            }
        }


    }

    return result;

}

} // namespace runtime
