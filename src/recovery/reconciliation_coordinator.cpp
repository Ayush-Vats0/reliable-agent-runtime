#include "runtime/recovery/reconciliation_coordinator.hpp"

#include <stdexcept>
#include <utility>

#include "runtime/environment/environment_integration_configuration_error.hpp"
#include "runtime/execution/execution_outcome.hpp"
#include "runtime/recovery/reconciliation_configuration_validator.hpp"

namespace runtime::recovery
{

ReconciliationCoordinator::ReconciliationCoordinator(
    const ReconciliationConfiguration& configuration,
    runtime::execution::ActionExecutor& action_executor,
    const runtime::IClock& clock
)
    : configuration_(configuration),
      action_executor_(action_executor),
      clock_(clock)
{
    const ReconciliationConfigurationValidationResult validation_result = ReconciliationConfigurationValidator::validate(configuration_);

    if (validation_result.status != ReconciliationConfigurationValidationStatus::VALID)
    {
        throw std::invalid_argument("Reconciliation configuration is invalid.");
    }
}

ReconciliationResult ReconciliationCoordinator::reconcile(const ReconciliationContext& context) const
{
    using runtime::execution::ExecutionOutcome;

    const runtime::TimePoint current_time = clock_.now();

    // Reject a processing-start timestamp that lies in the future.
    if (context.processingStartedAt() > current_time)
    {
        return ReconciliationResult(
            ReconciliationDisposition::INVALID_CONTEXT,
            std::nullopt,
            false);
    }

    // Enforce the total processing-duration limit.
    if (current_time - context.processingStartedAt() >= configuration_.maximumProcessingDuration())
    {
        return ReconciliationResult(
            ReconciliationDisposition::PROCESSING_DURATION_EXHAUSTED,
            std::nullopt,
            false);
    }

    // Enforce the per-Operation query limit.
    if (context.queriesPerformed() >= configuration_.maximumQueries())
    {
        return ReconciliationResult(
            ReconciliationDisposition::QUERY_LIMIT_EXHAUSTED,
            std::nullopt,
            false);
    }

    std::optional<runtime::execution::ExecutionResult> query_result;

    try
    {
       auto returned_result = action_executor_.queryResult(context.operationId(), context.attemptId());

    if (returned_result.has_value())
    {
        query_result.emplace(std::move(*returned_result));
    }
    }
    catch (const runtime::environment::EnvironmentIntegrationConfigurationError&)
    {
        return ReconciliationResult(
        ReconciliationDisposition::CONFIGURATION_ERROR,
        std::nullopt,
        true );
    }
    catch (...)
    {
        return ReconciliationResult(
        ReconciliationDisposition::QUERY_ERROR,
        std::nullopt,
        true);
    }

    // No recorded result is not proof of execution failure.
    if (!query_result.has_value())
    {
        return ReconciliationResult(
            ReconciliationDisposition::NO_RECORDED_RESULT,
            std::nullopt,
            true);
    }

    // Verify that the result belongs to the exact requested attempt.
    if (query_result->operationId() != context.operationId() || query_result->attemptId() != context.attemptId())
    {
        return ReconciliationResult(
            ReconciliationDisposition::INVALID_RESULT_IDENTITY,
            std::move(query_result),
            true);
    }

    ReconciliationDisposition disposition;

    switch (query_result->outcome())
    {
        case ExecutionOutcome::CONFIRMED_SUCCESS:
            disposition = ReconciliationDisposition::CONFIRMED_SUCCESS;
            break;

        case ExecutionOutcome::CONFIRMED_FAILURE:
            disposition = ReconciliationDisposition::CONFIRMED_FAILURE;
            break;

        case ExecutionOutcome::PENDING:
            disposition = ReconciliationDisposition::PENDING;
            break;

        case ExecutionOutcome::UNKNOWN:
            disposition = ReconciliationDisposition::UNKNOWN;
            break;

        default:
            return ReconciliationResult(
                ReconciliationDisposition::INVALID_EXECUTION_RESULT,
                std::move(query_result),
                true);
    }

    return ReconciliationResult(
        disposition,
        std::move(query_result),
        true);
}

}
