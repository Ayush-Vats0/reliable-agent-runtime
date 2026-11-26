#include "runtime/runtime_controller/runtime_controller.hpp"
#include "runtime/runtime_controller/action_processing_result.hpp"
#include "runtime/operation/operation_factory.hpp"
#include "runtime/operation_registry/operation_registration_result.hpp"

namespace runtime
{

RuntimeController::RuntimeController(
    environment::EnvironmentValidator& environment_validator,
    RestrictionRegistry& restriction_registry,
    AdmissionController& admission_controller,
    OperationRegistry& operation_registry,
    execution::ActionExecutor& action_executor,
    IClock& clock,
    IdentifierProvider& identifier_provider
)
    : environment_validator_(environment_validator),
      restriction_registry_(restriction_registry),
      admission_controller_(admission_controller),
      operation_registry_(operation_registry),
      action_executor_(action_executor),
      clock_(clock),
      identifier_provider_(identifier_provider)
{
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
        validation_result = environment_validator_.validateRequest(intent);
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
        precondition_result = environment_validator_.checkPreconditions(*validation_result.validated_action);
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
