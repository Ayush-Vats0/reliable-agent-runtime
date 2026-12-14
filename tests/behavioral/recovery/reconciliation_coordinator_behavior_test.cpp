#include "test_runner.hpp"

#include "runtime/clock/clock.hpp"
#include "runtime/common/time_point.hpp"

#include "runtime/environment/environment_integration_configuration_error.hpp"

#include "runtime/execution/action_executor.hpp"
#include "runtime/execution/environment_execution_port.hpp"
#include "runtime/execution/execution_result.hpp"
#include "runtime/execution/execution_request.hpp"
#include "runtime/execution/execution_outcome.hpp"
#include "runtime/execution/executor_health_status.hpp"

#include "runtime/recovery/reconciliation_configuration.hpp"
#include "runtime/recovery/reconciliation_configuration_validator.hpp"
#include "runtime/recovery/reconciliation_context.hpp"
#include "runtime/recovery/reconciliation_coordinator.hpp"
#include "runtime/recovery/reconciliation_result.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>


namespace
{

using namespace runtime;
using namespace runtime::execution;
using namespace runtime::recovery;

class FixedClock final : public IClock
{
public:

    explicit FixedClock(TimePoint initial_time = TimePoint{})
        : current_time_(initial_time)
    {
    }

    TimePoint now() const override
    {
        return current_time_;
    }

    void setNow(TimePoint new_time)
    {
        current_time_ = new_time;
    }

private:

    TimePoint current_time_;
};


enum class QueryMode
{
    RETURN_RESULT,
    NO_RESULT,
    THROW_CONFIGURATION_ERROR,
    THROW_OTHER_ERROR
};


class ControlledExecutionPort final : public EnvironmentExecutionPort
{
public:

    QueryMode mode{QueryMode::RETURN_RESULT};

    ExecutionOutcome result_outcome{ExecutionOutcome::CONFIRMED_SUCCESS};

    std::string result_operation_id{"operation-1"};
    std::string result_attempt_id{"attempt-1"};

    mutable std::uint32_t query_count{0};

    ExecutionResult execute(const ExecutionRequest& request) override
    {
        return ExecutionResult(
            request.operationId(),
            request.attemptId(),
            ExecutionOutcome::UNKNOWN
        );
    }

    std::optional<ExecutionResult> queryResult(
        const OperationId&,
        const AttemptId&) const override
    {
        ++query_count;

        switch (mode)
        {
            case QueryMode::NO_RESULT:
                return std::nullopt;

            case QueryMode::THROW_CONFIGURATION_ERROR:
                throw runtime::environment::
                    EnvironmentIntegrationConfigurationError(
                        "Controlled configuration error"
                    );

            case QueryMode::THROW_OTHER_ERROR:
                throw std::runtime_error(
                    "Controlled query error"
                );

            case QueryMode::RETURN_RESULT:
                return ExecutionResult{
                    OperationId{result_operation_id},
                    AttemptId{result_attempt_id},
                    result_outcome
                };
        }

        return std::nullopt;
    }

    ExecutorHealthStatus queryExecutorHealthStatus() const noexcept override
    {
        return ExecutorHealthStatus::HEALTHY;
    }
};


ReconciliationContext makeContext(
    std::uint32_t queries_performed = 0,
    TimePoint started_at = TimePoint{})
{
    return ReconciliationContext{
        OperationId{"operation-1"},
        AttemptId{"attempt-1"},
        queries_performed,
        started_at
    };
}


ReconciliationConfiguration makeValidConfiguration()
{
    return ReconciliationConfiguration{
        3,
        std::chrono::milliseconds{100}
    };
}


} // namespace


RELIABLE_AGENT_RUNTIME_TEST_CASE(
    reconciliation_configuration_validation)
{
    // Valid configuration.
    const ReconciliationConfiguration valid{
        3,
        std::chrono::milliseconds{100}
    };

    const auto valid_result =
        ReconciliationConfigurationValidator::validate(valid);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        valid_result.status ==
        ReconciliationConfigurationValidationStatus::VALID
    );

    // Zero maximum queries.
    const ReconciliationConfiguration zero_queries{
        0,
        std::chrono::milliseconds{100}
    };

    const auto query_validation = ReconciliationConfigurationValidator::validate(zero_queries);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        query_validation.status ==
        ReconciliationConfigurationValidationStatus::INVALID
    );

    // Zero processing duration.
    const ReconciliationConfiguration zero_duration{
        3,
        std::chrono::milliseconds{0}
    };

    const auto duration_validation = ReconciliationConfigurationValidator::validate(zero_duration);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        duration_validation.status ==
        ReconciliationConfigurationValidationStatus::INVALID
    );

    // Coordinator must reject invalid configuration.
    ControlledExecutionPort port;
    ActionExecutor executor{port};
    FixedClock clock;

    bool exception_thrown = false;

    try
    {
        ReconciliationCoordinator coordinator{
            zero_queries,
            executor,
            clock
        };

        (void)coordinator;
    }
    catch (const std::invalid_argument&)
    {
        exception_thrown = true;
    }

    RELIABLE_AGENT_RUNTIME_REQUIRE(exception_thrown);
}


RELIABLE_AGENT_RUNTIME_TEST_CASE(
    reconciliation_enforces_processing_and_query_limits)
{
    ControlledExecutionPort port;
    ActionExecutor executor{port};

    FixedClock clock{
        TimePoint{} + std::chrono::milliseconds{10}
    };

    ReconciliationCoordinator coordinator{
        makeValidConfiguration(),
        executor,
        clock
    };

    // Future processing-start timestamp.
    const auto future_context = makeContext(
        0,
        clock.now() + std::chrono::milliseconds{1}
    );

    const auto future_result =
        coordinator.reconcile(future_context);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        future_result.disposition() ==
        ReconciliationDisposition::INVALID_CONTEXT
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(!future_result.queryPerformed());

    // Processing duration exhausted exactly at the limit.
    clock.setNow(TimePoint{} + std::chrono::milliseconds{100});

    const auto duration_result = coordinator.reconcile(makeContext());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        duration_result.disposition() ==
        ReconciliationDisposition::PROCESSING_DURATION_EXHAUSTED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(!duration_result.queryPerformed());

    // Query limit exhausted.
    clock.setNow(
        TimePoint{} + std::chrono::milliseconds{10}
    );

    const auto query_limit_result = coordinator.reconcile(makeContext(3));

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        query_limit_result.disposition() ==
        ReconciliationDisposition::QUERY_LIMIT_EXHAUSTED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(!query_limit_result.queryPerformed());

    // None of these cases may reach the execution port.
    RELIABLE_AGENT_RUNTIME_REQUIRE(port.query_count == 0);
}


RELIABLE_AGENT_RUNTIME_TEST_CASE(reconciliation_classifies_execution_results)
{
    ControlledExecutionPort port;
    ActionExecutor executor{port};

    FixedClock clock{TimePoint{} + std::chrono::milliseconds{10}};

    ReconciliationCoordinator coordinator{
        makeValidConfiguration(),
        executor,
        clock
    };

    // Confirmed success.
    port.result_outcome = ExecutionOutcome::CONFIRMED_SUCCESS;

    const auto success = coordinator.reconcile(makeContext());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        success.disposition() ==
        ReconciliationDisposition::CONFIRMED_SUCCESS
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(success.queryPerformed());
    RELIABLE_AGENT_RUNTIME_REQUIRE(success.executionResult().has_value());

    // Confirmed failure.
    port.result_outcome = ExecutionOutcome::CONFIRMED_FAILURE;

    const auto failure = coordinator.reconcile(makeContext());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        failure.disposition() ==
        ReconciliationDisposition::CONFIRMED_FAILURE
    );

    // Pending.
    port.result_outcome = ExecutionOutcome::PENDING;

    const auto pending = coordinator.reconcile(makeContext());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        pending.disposition() ==
        ReconciliationDisposition::PENDING
    );

    // Unknown.
    port.result_outcome = ExecutionOutcome::UNKNOWN;

    const auto unknown = coordinator.reconcile(makeContext());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        unknown.disposition() ==
        ReconciliationDisposition::UNKNOWN
    );

    // No recorded result.
    port.mode = QueryMode::NO_RESULT;

    const auto no_record = coordinator.reconcile(makeContext());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        no_record.disposition() ==
        ReconciliationDisposition::NO_RECORDED_RESULT
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(no_record.queryPerformed());
    RELIABLE_AGENT_RUNTIME_REQUIRE(!no_record.executionResult().has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(port.query_count == 5);
}


RELIABLE_AGENT_RUNTIME_TEST_CASE(
    reconciliation_rejects_invalid_and_exceptional_results)
{
    ControlledExecutionPort port;
    ActionExecutor executor{port};

    FixedClock clock{TimePoint{} + std::chrono::milliseconds{10}};

    ReconciliationCoordinator coordinator{
        makeValidConfiguration(),
        executor,
        clock
    };

    // A result for another Operation must be rejected.
    port.result_operation_id = "operation-other";

    const auto wrong_operation = coordinator.reconcile(makeContext());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        wrong_operation.disposition() ==
        ReconciliationDisposition::INVALID_RESULT_IDENTITY
    );

    // A result for another Attempt must be rejected.
    port.result_operation_id = "operation-1";
    port.result_attempt_id = "attempt-other";

    const auto wrong_attempt = coordinator.reconcile(makeContext());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        wrong_attempt.disposition() ==
        ReconciliationDisposition::INVALID_RESULT_IDENTITY
    );

    // Invalid enum value must be rejected.
    port.result_attempt_id = "attempt-1";

    port.result_outcome = static_cast<ExecutionOutcome>(255);

    const auto invalid_outcome = coordinator.reconcile(makeContext());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        invalid_outcome.disposition() ==
        ReconciliationDisposition::INVALID_EXECUTION_RESULT
    );

    // Configuration error from the execution integration boundary.
    port.mode = QueryMode::THROW_CONFIGURATION_ERROR;

    const auto configuration_error = coordinator.reconcile(makeContext());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        configuration_error.disposition() ==
        ReconciliationDisposition::CONFIGURATION_ERROR
    );

    // Other query exceptions must become QUERY_ERROR.
    port.mode = QueryMode::THROW_OTHER_ERROR;

    const auto query_error = coordinator.reconcile(makeContext());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        query_error.disposition() ==
        ReconciliationDisposition::QUERY_ERROR
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(port.query_count == 5);
}
