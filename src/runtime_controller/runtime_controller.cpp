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
#include <string>
#include <optional>
#include <utility>

namespace runtime
{

RuntimeController::RuntimeController(std::shared_ptr<const environment::EnvironmentIntegration> environment_integration,
    IEventLoggerRuntimeService& event_logger_service, RestrictionRegistry& restriction_registry, AdmissionController& admission_controller,
    OperationRegistry& operation_registry, execution::ActionExecutor& action_executor, IClock& clock, IdentifierProvider& identifier_provider)
    : environment_integration_(std::move(environment_integration)), event_logger_service_(event_logger_service),
      restriction_registry_(restriction_registry), admission_controller_(admission_controller), operation_registry_(operation_registry),
      action_executor_(action_executor), clock_(clock), identifier_provider_(identifier_provider)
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

ActionProcessingResult RuntimeController::processAction(const ActionIntent& intent)
{
    ActionProcessingResult result{};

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

    // Expiration append failures prevent the assessment
    // from being treated as successfully completed.
    if (!restriction_result.expiration_failures.empty())
    {
        result.status = ActionProcessingStatus::RESTRICTION_ASSESSMENT_ERROR;

        for (const auto& failure : restriction_result.expiration_failures)
        {
            switch (failure.append_result)
            {
                case EventAppendResult::REJECTED_BY_POLICY:
                {
                    result.reason_codes.push_back("RESTRICTION_EXPIRATION_APPEND_REJECTED");

                    break;
                }

                case EventAppendResult::INVALID_EVENT:
                {
                    result.reason_codes.push_back("RESTRICTION_EXPIRATION_EVENT_INVALID");

                    break;
                }

                case EventAppendResult::APPENDED:
                {
                    // APPENDED cannot consistently appear
                    // in the expiration-failure collection.
                    result.reason_codes.push_back("RESTRICTION_EXPIRATION_RESULT_INCONSISTENT");

                    break;
                }

                default:
                {
                    result.reason_codes.push_back("RESTRICTION_EXPIRATION_RESULT_INVALID");

                    break;
                }
            }
        }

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
            // Successful registration must transfer ownership
            // to OperationRegistry.
            if (operation)
            {
                result.operation_id.reset();

                result.status = ActionProcessingStatus::OPERATION_REGISTRATION_ERROR;

                result.reason_codes.push_back("OPERATION_REGISTRATION_OWNERSHIP_INCONSISTENT");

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

                return result;
           }

           if (registered_operation == nullptr)
           {
               result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

               result.reason_codes.push_back("REGISTERED_OPERATION_NOT_FOUND");

               return result;
           }

            // Verify that Registry lookup returned the expected Operation.
            if (registered_operation->getOperationId() != *operation_id)
            {
                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back("REGISTERED_OPERATION_ID_MISMATCH");

                return result;
            }

            // Final consistency validation may terminally fail
            // an Operation only while it is VALIDATING.
            auto failFinalConsistencyValidation = [&](const char* reason_code) -> ActionProcessingResult
            {
                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back(reason_code);

                try
                {

                    if (registered_operation->getLifecycleState() != LifecycleState::VALIDATING)
                    {
                        result.reason_codes.push_back("FINAL_VALIDATION_FAILURE_DISPOSITION_NOT_APPLICABLE");

                        return result;
                    }

                    LifecycleAuthorization failure_authorization
                    {
                        *operation_id,
                        LifecycleState::VALIDATING,
                        LifecycleState::FAILED,
                        OperationFailureKind::FINAL_CONSISTENCY_VALIDATION_FAILURE,
                        std::string(reason_code)
                    };

                    const LifecycleTransitionResult failure_result = registered_operation->tryTransitionLifecycleState(failure_authorization);

                    const auto& stored_failure_kind = registered_operation->getFailureKind();

                    const auto& stored_failure_detail = registered_operation->getFailureDetail();

                    if (failure_result == LifecycleTransitionResult::TRANSITIONED && registered_operation->getLifecycleState() ==  LifecycleState::FAILED &&
                        stored_failure_kind.has_value() && *stored_failure_kind == OperationFailureKind::FINAL_CONSISTENCY_VALIDATION_FAILURE &&
                        stored_failure_detail.has_value() && *stored_failure_detail == reason_code)
                    {
                        return result;
                    }

                    result.reason_codes.push_back("FINAL_VALIDATION_FAILURE_DISPOSITION_FAILED");
                }
                catch (...)
                {
                    result.reason_codes.push_back("FINAL_VALIDATION_FAILURE_DISPOSITION_EXCEPTION");
                }

                return result;
            };

            // The newly registered Operation must still be IDLE.
            try
            {

                   if (registered_operation->getLifecycleState() != LifecycleState::IDLE)
                   {
                      result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                      result.reason_codes.push_back("REGISTERED_OPERATION_INITIAL_STATE_INVALID");

                      return result;
                   }
            }
            catch (...)
            {

                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back("REGISTERED_OPERATION_INITIAL_STATE_CHECK_EXCEPTION");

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

                return result;
            }

            if (transition_result != LifecycleTransitionResult::TRANSITIONED)
            {
                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back("OPERATION_INITIAL_LIFECYCLE_TRANSITION_FAILED");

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

                    return result;
                }
            }
            catch (...)
            {
                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back("FIRST_ATTEMPT_LIFECYCLE_STATE_CHECK_EXCEPTION");

                return result;
            }

            // A newly registered Operation must have no attempts.
            try
            {
                if (registered_operation->getAttemptCount() != 0)
                {
                    result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                    result.reason_codes.push_back("FIRST_ATTEMPT_INITIAL_COUNT_INVALID");

                    return result;
                }
            }
            catch (...)
            {
                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back("FIRST_ATTEMPT_INITIAL_COUNT_CHECK_EXCEPTION");

                return result;
            }

            std::optional<AttemptId> generated_attempt_id{};
           // Step 1: Generate the AttemptId.
           try
           {
               generated_attempt_id.emplace(identifier_provider_.nextAttemptId());
           }
           catch (...)
           {
               result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

               result.reason_codes.push_back("FIRST_ATTEMPT_ID_GENERATION_EXCEPTION");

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

                       return result;
                }
           }
           catch (...)
           {
               result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

               result.reason_codes.push_back("FIRST_ATTEMPT_AUTHORIZATION_CREATION_EXCEPTION");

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

                        return result;
               }

               case AttemptCreationResult::OPERATION_MISMATCH:
               {
                       result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                       result.reason_codes.push_back("FIRST_ATTEMPT_OPERATION_MISMATCH");

                       return result;
               }

               case AttemptCreationResult::STALE_AUTHORIZATION:
               {
                      result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                      result.reason_codes.push_back("FIRST_ATTEMPT_AUTHORIZATION_STALE");

                      return result;
               }

               case AttemptCreationResult::OPERATION_NOT_VALIDATING:
               {
                     result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                     result.reason_codes.push_back("FIRST_ATTEMPT_OPERATION_NOT_VALIDATING");

                     return result;
               }

               case AttemptCreationResult::DUPLICATE_ATTEMPT_ID:
               {
                     result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                     result.reason_codes.push_back("FIRST_ATTEMPT_ID_DUPLICATE");

                     return result;
               }

               case AttemptCreationResult::ATTEMPT_NUMBER_EXHAUSTED:
               {
                     result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                     result.reason_codes.push_back("FIRST_ATTEMPT_NUMBER_EXHAUSTED");

                     return result;
               }

               default:
               {
                     result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                     result.reason_codes.push_back("FIRST_ATTEMPT_CREATION_RESULT_INVALID");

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

                     return result;
               }
            }
            catch (...)
            {
                     result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                     result.reason_codes.push_back("FIRST_ATTEMPT_ASSOCIATION_COUNT_CHECK_EXCEPTION");

                     return result;
             }

            // Step 5: Verify that the Operation remains VALIDATING.
            try
            {
                if (registered_operation->getLifecycleState() != LifecycleState::VALIDATING)
                {
                     result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                     result.reason_codes.push_back("FIRST_ATTEMPT_LIFECYCLE_STATE_CHANGED");

                     return result;
                 }
            }
            catch (...)
            {
                     result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                     result.reason_codes.push_back("FIRST_ATTEMPT_LIFECYCLE_STATE_CHECK_EXCEPTION");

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
            if (registered_operation->getValidatedAction() != validation_result.validated_action)
            {
                return failFinalConsistencyValidation("OPERATION_VALIDATED_ACTION_MISMATCH");
            }

            if (registered_operation->getValidatedExpectedOutcome() != validation_result.validated_expected_outcome)
            {
                return failFinalConsistencyValidation("OPERATION_VALIDATED_EXPECTED_OUTCOME_MISMATCH");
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

                return result;
            }

            if (transition_result != LifecycleTransitionResult::TRANSITIONED)
            {
                result.status = ActionProcessingStatus::OPERATION_COORDINATION_ERROR;

                result.reason_codes.push_back("OPERATION_READY_TRANSITION_FAILED");

                return result;
            }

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

                return result;
            }

            result.status = ActionProcessingStatus::OPERATION_ACCEPTED;

            return result;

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

} // namespace runtime
