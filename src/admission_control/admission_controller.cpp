#include "runtime/admission_control/admission_controller.hpp"
#include "runtime/admission_control/policy_result_aggregator.hpp"
#include <exception>
#include <utility>
#include <vector>

namespace runtime
{

AdmissionControllerInitializationResult AdmissionController::initialize(const PolicyConfiguration& configuration)
{
    AdmissionControllerInitializationResult result{};

    if (initialized_)
    {
        result.status = AdmissionControllerInitializationStatus::ALREADY_INITIALIZED;

        return result;
    }

    auto validation_result = configuration_validator_.validate(configuration);

    result.configuration_validation_result = validation_result;

    if (validation_result.status != PolicyConfigurationValidationStatus::VALID)
    {
        result.status = AdmissionControllerInitializationStatus::CONFIGURATION_INVALID;

        return result;
    }

    std::vector<ConfiguredPolicy> initialized_policies;

    initialized_policies.reserve(configuration.entries().size());

    for (const auto& entry : configuration.entries())
    {
        PolicyInstantiationResult instantiation_result{};

        try
        {
            instantiation_result = policy_factory_.createPolicy(entry);
        }
        catch (const std::exception&)
        {
            result.status = AdmissionControllerInitializationStatus::POLICY_INSTANTIATION_ERROR;

            result.failed_policy_id = entry.policy_id;
            result.factory_error_code = "POLICY_FACTORY_EXCEPTION";

            return result;
        }
        catch (...)
        {
            result.status = AdmissionControllerInitializationStatus::POLICY_INSTANTIATION_ERROR;

            result.failed_policy_id = entry.policy_id;
            result.factory_error_code = "POLICY_FACTORY_UNKNOWN_EXCEPTION";

            return result;
        }

        if (instantiation_result.status != PolicyInstantiationStatus::SUCCESS)
        {
            result.status = AdmissionControllerInitializationStatus::POLICY_INSTANTIATION_ERROR;

            result.failed_policy_id = entry.policy_id;

            result.factory_error_code = instantiation_result.error_code.empty() ? "POLICY_FACTORY_ERROR" : std::move(instantiation_result.error_code);

            return result;
        }

        if (!instantiation_result.policy)
        {
            result.status = AdmissionControllerInitializationStatus::POLICY_INSTANTIATION_ERROR;

            result.failed_policy_id = entry.policy_id;
            result.factory_error_code = "FACTORY_RETURNED_NULL_POLICY";

            return result;
        }

        initialized_policies.push_back(ConfiguredPolicy{entry.policy_id, std::move(instantiation_result.policy)});
    }

    policies_ = std::move(initialized_policies);

    initialized_ = true;

    result.status = AdmissionControllerInitializationStatus::SUCCESS;

    return result;
}

AggregateAdmissionResult AdmissionController::evaluate(const ActionIntent& action_intent, const common::PolicyContext& policy_context) const
{
    if (!initialized_)
    {
        AggregateAdmissionResult result{};

        result.evaluation_status = AdmissionEvaluationStatus::ERROR;
        result.decision = std::nullopt;
        result.reason_codes.push_back("ADMISSION_CONTROLLER_NOT_INITIALIZED");

        return result;
    }

    std::vector<PolicyResult> policy_results;

    policy_results.reserve(policies_.size());

    for (const auto& configured_policy : policies_)
    {
        PolicyResult policy_result{};

        try
        {
            policy_result = configured_policy.policy->evaluate(action_intent, policy_context);

            // The controller owns policy identity.
            policy_result.policy_id = configured_policy.policy_id;
        }
        catch (const std::exception& exception)
        {
            policy_result.policy_id = configured_policy.policy_id;
            policy_result.outcome = PolicyOutcome::ERROR;

            policy_result.reason_codes.push_back("POLICY_EVALUATION_EXCEPTION");

            policy_result.error_message = exception.what();
        }
        catch (...)
        {
            policy_result.policy_id = configured_policy.policy_id;
            policy_result.outcome = PolicyOutcome::ERROR;

            policy_result.reason_codes.push_back("POLICY_EVALUATION_UNKNOWN_EXCEPTION");

            policy_result.error_message = "Policy evaluation threw an unknown exception.";
        }

        policy_results.push_back(std::move(policy_result));
    }

    return aggregatePolicyResults(std::move(policy_results));
}


bool AdmissionController::isInitialized() const noexcept
{
    return initialized_;
}

} // namespace runtime
