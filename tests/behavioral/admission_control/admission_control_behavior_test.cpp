#include "test_runner.hpp"

#include "runtime/admission_control/admission_controller.hpp"
#include "runtime/admission_control/policy_result_aggregator.hpp"
#include "runtime/admission_control/policy_type_catalogue.hpp"

#include "runtime/common/action_intent.hpp"
#include "runtime/common/policy_context.hpp"
#include "runtime/common/action_type_id.hpp"

#include <optional>
#include <string>
#include <vector>

namespace
{

runtime::ActionIntent makeTestActionIntent()
{
    // The Action Type Allowlist policy uses PolicyContext.
    // It does not inspect the ActionIntent payload.
    return runtime::ActionIntent{nullptr, nullptr};
}

runtime::PolicyConfiguration makeValidConfiguration()
{
    using namespace runtime;

    return PolicyConfiguration{
        std::vector<PolicyConfigurationEntry>{
            PolicyConfigurationEntry{
                "action-allowlist",
                admission_control::policy_types::ACTION_TYPE_ALLOWLIST,
                {
                    {
                        "allowed_action_types",
                        "WAREHOUSE_RECEIVE,WAREHOUSE_PICK"
                    }
                }
            }
        }
    };
}

} // namespace


RELIABLE_AGENT_RUNTIME_TEST_CASE(admission_controller_initialization_and_evaluation)
{
    using namespace runtime;

    AdmissionController controller;

    RELIABLE_AGENT_RUNTIME_REQUIRE(!controller.isInitialized());

    const auto initialization =
        controller.initialize(makeValidConfiguration());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        initialization.status ==
        AdmissionControllerInitializationStatus::SUCCESS);

    RELIABLE_AGENT_RUNTIME_REQUIRE(controller.isInitialized());

    // Reinitialization must not replace existing configuration.
    const auto repeated_initialization = controller.initialize(makeValidConfiguration());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        repeated_initialization.status ==
        AdmissionControllerInitializationStatus::ALREADY_INITIALIZED);

    const ActionIntent intent = makeTestActionIntent();

    // Allowed action.
    const common::PolicyContext allowed_context{common::ActionTypeId{"WAREHOUSE_RECEIVE"}};

    const auto allowed_result = controller.evaluate(intent, allowed_context);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        allowed_result.evaluation_status ==
        AdmissionEvaluationStatus::COMPLETED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(allowed_result.decision.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        allowed_result.decision.value() ==
        AdmissionDecision::ACCEPT
    );

    // Disallowed action.
    const common::PolicyContext rejected_context{common::ActionTypeId{"WAREHOUSE_TRANSFER"}};

    const auto rejected_result = controller.evaluate(intent, rejected_context);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        rejected_result.evaluation_status ==
        AdmissionEvaluationStatus::COMPLETED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(rejected_result.decision.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        rejected_result.decision.value() ==
        AdmissionDecision::REJECT
    );
}


RELIABLE_AGENT_RUNTIME_TEST_CASE(admission_controller_rejects_invalid_configuration)
{
    using namespace runtime;

    AdmissionController controller;

    PolicyConfiguration invalid_configuration{
        std::vector<PolicyConfigurationEntry>{
            PolicyConfigurationEntry{
                "action-allowlist",
                admission_control::policy_types::ACTION_TYPE_ALLOWLIST,
                {
                    {
                        "allowed_action_types",
                        "WAREHOUSE_RECEIVE,WAREHOUSE_RECEIVE"
                    }
                }
            }
        }
    };

    const auto initialization = controller.initialize(invalid_configuration);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        initialization.status ==
        AdmissionControllerInitializationStatus::CONFIGURATION_INVALID
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(!controller.isInitialized());
}


RELIABLE_AGENT_RUNTIME_TEST_CASE(admission_decision_aggregation_fail_closed)
{
    using namespace runtime;

    const auto make_result = [](const std::string& id, PolicyOutcome outcome)
        {
            return PolicyResult{
                id,
                {},
                std::nullopt,
                outcome
            };
        };

    // REJECT takes precedence over HOLD.
    const auto reject_and_hold = aggregatePolicyResults(
        {
            make_result("policy-hold", PolicyOutcome::HOLD),
            make_result("policy-reject", PolicyOutcome::REJECT)
        }
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        reject_and_hold.evaluation_status ==
        AdmissionEvaluationStatus::COMPLETED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        reject_and_hold.decision.has_value()
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        reject_and_hold.decision.value() ==
        AdmissionDecision::REJECT
    );

    // An ERROR prevents a reliable aggregate decision.
    const auto evaluation_error = aggregatePolicyResults(
        {
            make_result("policy-pass", PolicyOutcome::PASS),
            make_result("policy-error", PolicyOutcome::ERROR),
            make_result("policy-reject", PolicyOutcome::REJECT)
        }
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        evaluation_error.evaluation_status ==
        AdmissionEvaluationStatus::ERROR
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(!evaluation_error.decision.has_value());

    // An empty policy set must not implicitly permit admission.
    const auto empty_result = aggregatePolicyResults({});

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        empty_result.evaluation_status ==
        AdmissionEvaluationStatus::ERROR
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(!empty_result.decision.has_value());
}
