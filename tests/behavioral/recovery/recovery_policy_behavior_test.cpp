#include "test_runner.hpp"

#include "runtime/recovery/recovery_policy.hpp"
#include "runtime/recovery/recovery_policy_configuration.hpp"
#include "runtime/recovery/recovery_decision_context.hpp"
#include "runtime/recovery/recovery_decision.hpp"
#include "runtime/recovery/recovery_failure_class.hpp"
#include "runtime/recovery/retry_safety.hpp"

#include <cstdint>
#include <stdexcept>

namespace
{

using namespace runtime::recovery;

RecoveryDecisionContext makeContext(
    RecoveryFailureClass failure_class,
    RetrySafety retry_safety,
    std::uint32_t attempts_used)
{
    return RecoveryDecisionContext{
        failure_class,
        retry_safety,
        attempts_used
    };
}

} // namespace


RELIABLE_AGENT_RUNTIME_TEST_CASE(recovery_policy_configuration_validation)
{
    // A positive maximum-attempt limit must be accepted.
    RecoveryPolicy valid_policy{RecoveryPolicyConfiguration{3}};

    (void)valid_policy;

    // Zero maximum attempts must be rejected.
    bool exception_thrown = false;

    try
    {
        RecoveryPolicy invalid_policy{RecoveryPolicyConfiguration{0}};

        (void)invalid_policy;
    }
    catch (const std::invalid_argument&)
    {
        exception_thrown = true;
    }

    RELIABLE_AGENT_RUNTIME_REQUIRE(exception_thrown);
}


RELIABLE_AGENT_RUNTIME_TEST_CASE(recovery_policy_approves_eligible_retries)
{
    RecoveryPolicy policy{RecoveryPolicyConfiguration{3}};

    // Confirmed execution failure with established retry safety.
    const auto failure_decision = policy.evaluate(
        makeContext(
            RecoveryFailureClass::CONFIRMED_EXECUTION_FAILURE,
            RetrySafety::SAFE,
            1
        )
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        failure_decision.decisionType() ==
        RecoveryDecisionType::RETRY_APPROVED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        failure_decision.reason() ==
        RecoveryDecisionReason::RETRY_ELIGIBLE
    );

    // Outcome mismatch may also be retryable when safety is established.
    const auto mismatch_decision = policy.evaluate(
        makeContext(
            RecoveryFailureClass::OUTCOME_MISMATCH,
            RetrySafety::SAFE,
            1
        )
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        mismatch_decision.decisionType() ==
        RecoveryDecisionType::RETRY_APPROVED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        mismatch_decision.reason() ==
        RecoveryDecisionReason::RETRY_ELIGIBLE
    );
}


RELIABLE_AGENT_RUNTIME_TEST_CASE(recovery_policy_rejects_unsafe_or_ineligible_retries)
{
    RecoveryPolicy policy{RecoveryPolicyConfiguration{3}};

    // Invalid action must never be retried.
    const auto invalid_action = policy.evaluate(
        makeContext(
            RecoveryFailureClass::INVALID_ACTION,
            RetrySafety::SAFE,
            1
        )
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        invalid_action.decisionType() ==
        RecoveryDecisionType::RETRY_REJECTED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        invalid_action.reason() ==
        RecoveryDecisionReason::INVALID_ACTION
    );

    // Unresolved outcome requires reconciliation, not retry.
    const auto unresolved = policy.evaluate(
        makeContext(
            RecoveryFailureClass::UNRESOLVED_EXECUTION_OUTCOME,
            RetrySafety::SAFE,
            1
        )
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        unresolved.decisionType() ==
        RecoveryDecisionType::RECONCILIATION_REQUIRED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        unresolved.reason() ==
        RecoveryDecisionReason::UNRESOLVED_EXECUTION_OUTCOME
    );

    // An unsafe retry must be rejected.
    const auto unsafe = policy.evaluate(
        makeContext(
            RecoveryFailureClass::CONFIRMED_EXECUTION_FAILURE,
            RetrySafety::UNSAFE,
            1
        )
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(unsafe.reason() == RecoveryDecisionReason::RETRY_UNSAFE);

    // Unestablished retry safety must be rejected.
    const auto not_established = policy.evaluate(
        makeContext(
            RecoveryFailureClass::CONFIRMED_EXECUTION_FAILURE,
            RetrySafety::NOT_ESTABLISHED,
            1
        )
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        not_established.reason() ==
        RecoveryDecisionReason::RETRY_SAFETY_NOT_ESTABLISHED
    );

    // No previous attempt must be rejected.
    const auto no_prior_attempt = policy.evaluate(
        makeContext(
            RecoveryFailureClass::CONFIRMED_EXECUTION_FAILURE,
            RetrySafety::SAFE,
            0
        )
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        no_prior_attempt.reason() ==
        RecoveryDecisionReason::NO_PRIOR_ATTEMPT
    );

    // The configured maximum attempt limit must be enforced.
    const auto maximum_reached = policy.evaluate(
        makeContext(
            RecoveryFailureClass::CONFIRMED_EXECUTION_FAILURE,
            RetrySafety::SAFE,
            3
        )
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        maximum_reached.reason() ==
        RecoveryDecisionReason::MAXIMUM_ATTEMPTS_REACHED
    );

    // Invalid enum values must fail closed.
    const auto invalid_context = policy.evaluate(
        makeContext(
            static_cast<RecoveryFailureClass>(999),
            RetrySafety::SAFE,
            1
        )
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        invalid_context.reason() ==
        RecoveryDecisionReason::INVALID_RECOVERY_CONTEXT
    );
}
