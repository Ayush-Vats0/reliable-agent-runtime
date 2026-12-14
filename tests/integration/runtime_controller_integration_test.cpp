#include "test_runner.hpp"
#include "runtime/runtime_controller/runtime_controller.hpp"
#include "runtime/runtime_controller/identifier_provider.hpp"
#include "runtime/clock/clock.hpp"
#include "runtime/operation_registry/operation_registry.hpp"
#include "runtime/restriction_registry/restriction_registry.hpp"
#include "runtime/admission_control/admission_controller.hpp"
#include "runtime/admission_control/policy_type_catalogue.hpp"
#include "runtime/event_logger/event_logger.hpp"
#include "runtime/event_logger/in_memory_event_storage.hpp"
#include "runtime/event_logger/global_cooldown_controller.hpp"
#include "runtime/execution/action_executor.hpp"
#include "runtime/recovery/recovery_policy_configuration.hpp"
#include "runtime/recovery/reconciliation_configuration.hpp"
#include "runtime/simulated_environment/warehouse_simulator.hpp"
#include "runtime/simulated_environment/warehouse_environment_integration_factory.hpp"
#include "runtime/simulated_environment/warehouse_action_payloads.hpp"
#include "runtime/simulated_environment/warehouse_expected_outcomes.hpp"
#include "runtime/operation/lifecycle_state.hpp"
#include "runtime/operation/execution_status.hpp"
#include "runtime/verification/verification_outcome.hpp"
#include "runtime/restriction_registry/restriction_query.hpp"
#include "runtime/execution/environment_execution_port.hpp"
#include "runtime/simulated_environment/warehouse_execution_port.hpp"
#include "runtime/event_logger/late_resolution_warning_event.hpp"
#include <functional>
#include <optional>
#include <stdexcept>
#include <utility>
#include <variant>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <algorithm>

namespace
{

using namespace runtime;


class FixedClock final : public IClock
{
public:

    TimePoint now() const override
    {
        return current_time_;
    }

    void advanceBy(std::chrono::seconds duration)
    {
        current_time_ += duration;
    }

private:

    TimePoint current_time_{};
};


class SequentialEventIdProvider final : public IEventIdProvider
{
public:

    EventId nextEventId() override
    {
        return EventId{
            "event-" + std::to_string(next_id_++)
        };
    }

private:

    std::uint64_t next_id_{1};
};


class SequentialIdentifierProvider final : public IdentifierProvider
{
public:

    OperationId nextOperationId() override
    {
        return OperationId{
            "operation-" + std::to_string(next_operation_id_++)
        };
    }

    AttemptId nextAttemptId() override
    {
        return AttemptId{
            "attempt-" + std::to_string(next_attempt_id_++)
        };
    }

    RestrictionId nextRestrictionId() override
    {
        return RestrictionId{
            "restriction-" + std::to_string(next_restriction_id_++)
        };
    }

private:

    std::uint64_t next_operation_id_{1};
    std::uint64_t next_attempt_id_{1};
    std::uint64_t next_restriction_id_{1};
};

class DelayedAuthoritativeWarehouseExecutionPort final
    : public execution::EnvironmentExecutionPort
{
public:
    explicit DelayedAuthoritativeWarehouseExecutionPort(
        warehouse::WarehouseSimulator& simulator)
        : warehouse_execution_port_{simulator}
    {
    }

    [[nodiscard]]
    execution::ExecutionResult execute(const execution::ExecutionRequest& request) override
    {
        ++execution_call_count_;

        execution::ExecutionResult actual_result = warehouse_execution_port_.execute(request);

        // The real Warehouse adapter performs the action and produces
        // genuine evidence. Only the availability of its result is delayed.
        if (actual_result.outcome() != execution::ExecutionOutcome::CONFIRMED_SUCCESS || !actual_result.evidence())
        {
            return actual_result;
        }

        if (!authoritative_result_.has_value())
        {
            authoritative_result_.emplace(std::move(actual_result));
        }

        return execution::ExecutionResult(
            request.operationId(),
            request.attemptId(),
            execution::ExecutionOutcome::PENDING,
            {},
            execution::ExecutionEffectDisposition::EFFECT_UNKNOWN);
    }

    [[nodiscard]]
    std::optional<execution::ExecutionResult> queryResult(
        const OperationId&,
        const AttemptId&) const override
    {
        ++query_call_count_;
        return std::nullopt;
    }

    [[nodiscard]]
    execution::ExecutorHealthStatus queryExecutorHealthStatus()
        const noexcept override
    {
        return warehouse_execution_port_.queryExecutorHealthStatus();
    }

    [[nodiscard]]
    execution::AuthoritativeExecutionUpdate releaseAuthoritativeUpdate()
    {
        if (!authoritative_result_.has_value())
        {
            throw std::logic_error("No confirmed Warehouse result is available for late release.");
        }

        if (authoritative_update_released_)
        {
            throw std::logic_error("The authoritative Warehouse result has already been released.");
        }

        authoritative_update_released_ = true;

        // Legal because this is a trusted derived EnvironmentExecutionPort.
        return createAuthoritativeUpdate(*authoritative_result_);
    }

    [[nodiscard]]
    std::size_t executionCallCount() const noexcept
    {
        return execution_call_count_;
    }

    [[nodiscard]]
    std::size_t queryCallCount() const noexcept
    {
        return query_call_count_;
    }

private:
    warehouse::WarehouseExecutionPort warehouse_execution_port_;

    std::optional<execution::ExecutionResult> authoritative_result_;

    std::size_t execution_call_count_{0};

    mutable std::size_t query_call_count_{0};

    bool authoritative_update_released_{false};
};

class RuntimeFixture final
{
public:

    FixedClock clock;

    InMemoryEventStorage storage;

    IEventStorage& event_storage;

    GlobalCooldownController cooldown{MonotonicTimePoint::duration::zero()};

    SequentialEventIdProvider event_id_provider;

    EventLogger event_logger{
        storage,
        cooldown,
        event_id_provider
    };

    RestrictionRegistry restriction_registry{
        clock,
        event_logger,
        event_logger
    };

    AdmissionController admission_controller;

    OperationRegistry operation_registry;

    std::shared_ptr<warehouse::WarehouseSimulator> simulator;

    std::shared_ptr<const environment::EnvironmentIntegration>
        environment_integration;

    std::unique_ptr<execution::ActionExecutor> action_executor;

    SequentialIdentifierProvider identifier_provider;

    std::unique_ptr<RuntimeController> runtime_controller;

    using ExecutionPortFactory = std::function<std::shared_ptr<execution::EnvironmentExecutionPort>(warehouse::WarehouseSimulator&)>;

    explicit RuntimeFixture(const std::string& allowed_action_types,GlobalCooldownController::CooldownDuration event_logger_cooldown_duration =
        GlobalCooldownController::CooldownDuration::zero(), IEventStorage* storage_override = nullptr, ExecutionPortFactory execution_port_factory = {})
        : event_storage{storage_override != nullptr ? *storage_override : static_cast<IEventStorage&>(storage)}, cooldown{event_logger_cooldown_duration},
          event_logger{event_storage, cooldown, event_id_provider}
    {
        PolicyConfiguration configuration{
            std::vector<PolicyConfigurationEntry>{
                PolicyConfigurationEntry{
                    "warehouse-policy",
                    admission_control::policy_types::ACTION_TYPE_ALLOWLIST,
                    {
                        {
                            "allowed_action_types",
                            allowed_action_types
                        }
                    }
                }
            }
        };

        const auto initialization_result = admission_controller.initialize(configuration);

        if (initialization_result.status != AdmissionControllerInitializationStatus::SUCCESS)
        {
            throw std::runtime_error("Runtime fixture Admission Controller initialization failed.");
        }

        simulator = std::make_shared<warehouse::WarehouseSimulator>(
            std::vector<std::string>{"SKU-1"},
            std::vector<warehouse::WarehouseLocationDefinition>{
                {"LOCATION-A", 10}
            },
            std::vector<warehouse::WarehouseInventoryEntry>{
                {"SKU-1", "LOCATION-A", 5}
            }
        );

        if (execution_port_factory)
        {
           auto execution_port = execution_port_factory(*simulator);

           environment_integration =
             warehouse::WarehouseEnvironmentIntegrationFactory::createWithExecutionPort(
                 simulator,
                   std::move(execution_port));
        }
        else
        {
            environment_integration =
               warehouse::WarehouseEnvironmentIntegrationFactory::create(
                    simulator);
        }

        action_executor =
            std::make_unique<execution::ActionExecutor>(
                environment_integration->executionPort()
            );

        runtime_controller =
            std::make_unique<RuntimeController>(
                environment_integration,
                event_logger,
                restriction_registry,
                admission_controller,
                operation_registry,
                *action_executor,
                clock,
                identifier_provider,
                recovery::RecoveryPolicyConfiguration{3},
                recovery::ReconciliationConfiguration{
                    3,
                    std::chrono::milliseconds{1000}
                }
            );
    }
};

class ConflictingEventStorage final : public IEventStorage
{
public:

    StorageAppendResult append(const EventRecord&) override
    {
        ++append_calls;

        return StorageAppendResult{StorageAppendStatus::EVENT_ID_CONFLICT};
    }

    StoredEventQueryResult query(const PendingEvent&) const override
    {
        return StoredEventQueryResult{StoredEventStatus::UNKNOWN};
    }

    std::size_t append_calls{0};
};

ActionIntent makeReceiveIntent()
{
    return ActionIntent{
        std::make_shared<warehouse::ReceiveStockAction>(
            "SKU-1",
            "LOCATION-A",
            2
        ),
        std::make_shared<warehouse::InventoryQuantityExpectedOutcome>(
            "SKU-1",
            "LOCATION-A",
            7
        )
    };
}


} // namespace


RELIABLE_AGENT_RUNTIME_TEST_CASE(runtime_successful_warehouse_action_end_to_end)
{
    RuntimeFixture fixture{"warehouse.receive_stock"};

    // Initial environment state.
    const auto initial_quantity =
        fixture.simulator->inventoryQuantity(
            "SKU-1",
            "LOCATION-A"
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(initial_quantity.has_value());
    RELIABLE_AGENT_RUNTIME_REQUIRE(initial_quantity.value() == 5);

    // Stage 1: Submit an action through Runtime Controller.
    const ActionProcessingResult processing_result =
        fixture.runtime_controller->processAction(
            makeReceiveIntent()
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        processing_result.status ==
        ActionProcessingStatus::PRE_EXECUTION_EVENT_PENDING
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(processing_result.operation_id.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(fixture.operation_registry.size() == 1);

    const OperationId& operation_id = processing_result.operation_id.value();

    // Stage 2: Advance the Runtime.
    // This processes the Event Logger barrier and the eligible
    // execution workflow through the real components.
    const AdvancePendingOperationsResult advancement_result = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!advancement_result.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(advancement_result.execution_results.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(advancement_result.verification_results.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        advancement_result.verification_results.front().outcome() ==
        verification::VerificationOutcome::MATCH
    );

    // Stage 3: Inspect the authoritative Operation snapshot.
    const auto operation_snapshot = fixture.runtime_controller->getOperationResult(operation_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(operation_snapshot.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        operation_snapshot->lifecycle_state ==
        LifecycleState::COMPLETED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(operation_snapshot->attempts.size() == 1);

    const ExecutionAttemptSnapshot& attempt = operation_snapshot->attempts.front();

    RELIABLE_AGENT_RUNTIME_REQUIRE(attempt.operation_id == operation_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(attempt.attempt_number == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(attempt.status == ExecutionStatus::SUCCEEDED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(attempt.verification_outcome.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        attempt.verification_outcome.value() ==
        verification::VerificationOutcome::MATCH
    );

    // Stage 4: Confirm the environment's resulting state.
    const auto final_quantity =
        fixture.simulator->inventoryQuantity(
            "SKU-1",
            "LOCATION-A"
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_quantity.has_value());
    RELIABLE_AGENT_RUNTIME_REQUIRE(final_quantity.value() == 7);

    // The pre-execution authorization event must be recorded.
    RELIABLE_AGENT_RUNTIME_REQUIRE(fixture.storage.getSnapshot().size() >= 1);
}


RELIABLE_AGENT_RUNTIME_TEST_CASE(runtime_admission_rejection_prevents_operation_creation)
{
    // The policy allows inspection, not stock receipt.
    RuntimeFixture fixture{"warehouse.inspect_inventory"};

    const ActionProcessingResult processing_result =
        fixture.runtime_controller->processAction(
            makeReceiveIntent()
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        processing_result.status ==
        ActionProcessingStatus::ADMISSION_REJECTED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(!processing_result.operation_id.has_value());

    // Admission rejection must occur before Operation creation.
    RELIABLE_AGENT_RUNTIME_REQUIRE(fixture.operation_registry.empty());

    // No pre-execution authorization event should be submitted.
    RELIABLE_AGENT_RUNTIME_REQUIRE(fixture.storage.getSnapshot().empty());

    // Environment state must remain unchanged.
    const auto quantity =
        fixture.simulator->inventoryQuantity(
            "SKU-1",
            "LOCATION-A"
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(quantity.has_value());
    RELIABLE_AGENT_RUNTIME_REQUIRE(quantity.value() == 5);
}


RELIABLE_AGENT_RUNTIME_TEST_CASE(runtime_executor_health_blocks_dispatch_until_healthy_observation)
{
    RuntimeFixture fixture{"warehouse.receive_stock"};

    // Make the shared executor explicitly unhealthy.
    fixture.simulator->setExecutorHealthStatus(execution::ExecutorHealthStatus::UNHEALTHY);

    // Submit an otherwise valid action.
    const ActionProcessingResult processing_result =
        fixture.runtime_controller->processAction(
            makeReceiveIntent());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        processing_result.status ==
        ActionProcessingStatus::PRE_EXECUTION_EVENT_PENDING
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(processing_result.operation_id.has_value());

    const OperationId operation_id = processing_result.operation_id.value();

    // First advancement observes UNHEALTHY.
    const auto blocked_advancement = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE( !blocked_advancement.coordination_failure.has_value());

    // No execution or verification may occur.
    RELIABLE_AGENT_RUNTIME_REQUIRE(blocked_advancement.execution_results.empty());

    RELIABLE_AGENT_RUNTIME_REQUIRE(blocked_advancement.verification_results.empty());

    // Inspect the retained Operation and Attempt.
    const auto blocked_snapshot = fixture.runtime_controller->getOperationResult(operation_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(blocked_snapshot.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        blocked_snapshot->lifecycle_state ==
        LifecycleState::READY
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(blocked_snapshot->attempts.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        blocked_snapshot->attempts.front().status ==
        ExecutionStatus::NOT_STARTED
    );

    // The environment must remain unchanged.
    const auto blocked_quantity =
        fixture.simulator->inventoryQuantity(
            "SKU-1",
            "LOCATION-A"
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(blocked_quantity.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(blocked_quantity.value() == 5);

    // A subsequent explicit HEALTHY observation should clear
    // the provisional local dispatch block.
    fixture.simulator->setExecutorHealthStatus(execution::ExecutorHealthStatus::HEALTHY);

    const auto resumed_advancement = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!resumed_advancement.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(resumed_advancement.execution_results.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(resumed_advancement.verification_results.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        resumed_advancement.verification_results.front().outcome() ==
        verification::VerificationOutcome::MATCH
    );

    // The original Attempt should now complete successfully.
    const auto completed_snapshot = fixture.runtime_controller->getOperationResult(operation_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(completed_snapshot.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        completed_snapshot->lifecycle_state ==
        LifecycleState::COMPLETED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(completed_snapshot->attempts.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(completed_snapshot->attempts.front().attempt_number == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        completed_snapshot->attempts.front().status ==
        ExecutionStatus::SUCCEEDED
    );

    // The original action executes exactly once.
    const auto final_quantity =
        fixture.simulator->inventoryQuantity(
            "SKU-1",
            "LOCATION-A"
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_quantity.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_quantity.value() == 7);
}


RELIABLE_AGENT_RUNTIME_TEST_CASE(runtime_executor_health_block_holds_new_actions)
{
    RuntimeFixture fixture{
        "warehouse.receive_stock"
    };

    fixture.simulator->setExecutorHealthStatus(execution::ExecutorHealthStatus::UNHEALTHY);

    // Register the first action.
    const ActionProcessingResult first_result =
        fixture.runtime_controller->processAction(
            makeReceiveIntent()
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        first_result.status ==
        ActionProcessingStatus::PRE_EXECUTION_EVENT_PENDING
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(first_result.operation_id.has_value());

    // Advance Runtime so it observes the unhealthy executor.
    const auto advancement_result = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!advancement_result.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(advancement_result.execution_results.empty());

    // Record the state after the first action has been registered
    // and the executor-health block has been established.
    const std::size_t registered_operations = fixture.operation_registry.size();

    const std::size_t recorded_events = fixture.storage.getSnapshot().size();

    const auto inventory_before =
        fixture.simulator->inventoryQuantity(
            "SKU-1",
            "LOCATION-A"
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(inventory_before.has_value());
    RELIABLE_AGENT_RUNTIME_REQUIRE(inventory_before.value() == 5);

    // Submit another otherwise valid action while health is blocked.
    const ActionProcessingResult second_result =
        fixture.runtime_controller->processAction(
            makeReceiveIntent()
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        second_result.status ==
        ActionProcessingStatus::ADMISSION_HOLD
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(!second_result.operation_id.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        std::find(
            second_result.reason_codes.begin(),
            second_result.reason_codes.end(),
            "EXECUTOR_HEALTH_DISPATCH_BLOCKED"
        ) != second_result.reason_codes.end()
    );

    // The held request must not create another Operation.
    RELIABLE_AGENT_RUNTIME_REQUIRE(
        fixture.operation_registry.size() ==
        registered_operations
    );

    // Nor should it submit another pre-execution event.
    RELIABLE_AGENT_RUNTIME_REQUIRE(
        fixture.storage.getSnapshot().size() ==
        recorded_events
    );

    // The environment must remain unchanged.
    const auto inventory_after =
        fixture.simulator->inventoryQuantity(
            "SKU-1",
            "LOCATION-A"
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(inventory_after.has_value());
    RELIABLE_AGENT_RUNTIME_REQUIRE(inventory_after.value() == 5);
}


RELIABLE_AGENT_RUNTIME_TEST_CASE(runtime_executor_health_threshold_registers_registry_restriction)
{
    RuntimeFixture fixture{"warehouse.receive_stock"};

    fixture.simulator->setExecutorHealthStatus(execution::ExecutorHealthStatus::UNHEALTHY);

    const ActionProcessingResult processing_result =
        fixture.runtime_controller->processAction(
            makeReceiveIntent()
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        processing_result.status ==
        ActionProcessingStatus::PRE_EXECUTION_EVENT_PENDING
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(processing_result.operation_id.has_value());

    const OperationId operation_id = processing_result.operation_id.value();

    // Observation 1: the executor is explicitly unhealthy.
    const auto first_advancement = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!first_advancement.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(first_advancement.execution_results.empty());

    // Observation 2: health remains explicitly unhealthy.
    const auto second_advancement = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!second_advancement.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(second_advancement.execution_results.empty());

    // The threshold must not have been reached after only two
    // consecutive unhealthy observations.
    const RestrictionQuery health_restriction_query{
        RestrictionType::EXECUTOR_HEALTH,
        RestrictionStatus::ACTIVE
    };

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        fixture.restriction_registry.queryRestrictions(
            health_restriction_query
        ).empty()
    );

    // Observation 3: this reaches the configured threshold.
    const auto third_advancement = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!third_advancement.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(third_advancement.execution_results.empty());

    RELIABLE_AGENT_RUNTIME_REQUIRE(third_advancement.verification_results.empty());

    // Registration has been submitted, but its Event Logger
    // transaction has not yet been confirmed.
    RELIABLE_AGENT_RUNTIME_REQUIRE(
        fixture.restriction_registry.queryRestrictions(
            health_restriction_query
        ).empty()
    );

    // The Operation must remain blocked and retain its original
    // Attempt. Reaching the threshold must not dispatch it.
    const auto blocked_snapshot = fixture.runtime_controller->getOperationResult(operation_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(blocked_snapshot.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        blocked_snapshot->lifecycle_state ==
        LifecycleState::READY
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(blocked_snapshot->attempts.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        blocked_snapshot->attempts.front().status ==
        ExecutionStatus::NOT_STARTED
    );

    // Next advancement processes the registration event and
    // allows the Registry to confirm the transaction.
    const auto confirmation_advancement = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!confirmation_advancement.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(confirmation_advancement.execution_results.empty());

    RELIABLE_AGENT_RUNTIME_REQUIRE(confirmation_advancement.verification_results.empty());

    // Now the Registry must expose exactly one active
    // executor-health restriction.
    const auto active_health_restrictions =
        fixture.restriction_registry.queryRestrictions(
            health_restriction_query
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(active_health_restrictions.size() == 1);

    const RestrictionSnapshot& restriction = active_health_restrictions.front();

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        restriction.restriction_type ==
        RestrictionType::EXECUTOR_HEALTH
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(restriction.status == RestrictionStatus::ACTIVE);

    RELIABLE_AGENT_RUNTIME_REQUIRE(restriction.version == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(!restriction.expires_at.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(!restriction.activation_reason.empty());

    // The environment must not have been mutated while the
    // executor-health restriction was being registered.
    const auto final_quantity =
        fixture.simulator->inventoryQuantity(
            "SKU-1",
            "LOCATION-A"
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_quantity.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_quantity.value() == 5);
}

RELIABLE_AGENT_RUNTIME_TEST_CASE(runtime_executor_health_cooldown_reassessment_and_release)
{
    RuntimeFixture fixture{"warehouse.receive_stock"};

    fixture.simulator->setExecutorHealthStatus(execution::ExecutorHealthStatus::UNHEALTHY);

    const ActionProcessingResult processing_result =
        fixture.runtime_controller->processAction(
            makeReceiveIntent()
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        processing_result.status ==
        ActionProcessingStatus::PRE_EXECUTION_EVENT_PENDING
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(processing_result.operation_id.has_value());

    const OperationId operation_id = processing_result.operation_id.value();

    // Three consecutive unhealthy observations trigger
    // executor-health restriction registration.
    for (int observation = 0; observation < 3; ++observation)
    {
        const auto advancement = fixture.runtime_controller->advancePendingOperations();

        RELIABLE_AGENT_RUNTIME_REQUIRE(!advancement.coordination_failure.has_value());

        RELIABLE_AGENT_RUNTIME_REQUIRE(advancement.execution_results.empty());
    }

    // Resolve the registration transaction.
    const auto registration_confirmation = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!registration_confirmation.coordination_failure.has_value());

    const RestrictionQuery active_health_query{
        RestrictionType::EXECUTOR_HEALTH,
        RestrictionStatus::ACTIVE
    };

    const auto initially_active =
        fixture.restriction_registry.queryRestrictions(
            active_health_query
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(initially_active.size() == 1);

    // Move to one second before the cooldown expires.
    fixture.clock.advanceBy(std::chrono::seconds{59});

    // Even though health is now healthy, Runtime must not
    // reassess before the cooldown deadline.
    fixture.simulator->setExecutorHealthStatus(execution::ExecutorHealthStatus::HEALTHY);

    const auto before_expiry = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!before_expiry.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(before_expiry.execution_results.empty());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        fixture.restriction_registry.queryRestrictions(
            active_health_query
        ).size() == 1
    );

    // At the 60-second boundary, report UNHEALTHY.
    // Runtime must retain the restriction and extend the
    // cooldown by another 60 seconds from the current time.
    fixture.clock.advanceBy(std::chrono::seconds{1});

    fixture.simulator->setExecutorHealthStatus(execution::ExecutorHealthStatus::UNHEALTHY);

    const auto unhealthy_reassessment = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!unhealthy_reassessment.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(unhealthy_reassessment.execution_results.empty());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        fixture.restriction_registry.queryRestrictions(
            active_health_query
        ).size() == 1
    );

    // One second before the extended deadline, a healthy
    // status must still not trigger release.
    fixture.clock.advanceBy(std::chrono::seconds{59});

    fixture.simulator->setExecutorHealthStatus(execution::ExecutorHealthStatus::HEALTHY);

    const auto before_extended_expiry =fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!before_extended_expiry.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        fixture.restriction_registry.queryRestrictions(
            active_health_query
        ).size() == 1
    );

    // At the extended deadline, HEALTHY permits Runtime to
    // initiate the Registry release transaction.
    fixture.clock.advanceBy(std::chrono::seconds{1});

    const auto release_initiation = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!release_initiation.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(release_initiation.execution_results.empty());

    // Resolve the pending release transaction.
    const auto release_confirmation = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!release_confirmation.coordination_failure.has_value());

    // The active restriction must now be gone.
    RELIABLE_AGENT_RUNTIME_REQUIRE(
        fixture.restriction_registry.queryRestrictions(
            active_health_query
        ).empty()
    );

    const RestrictionQuery released_health_query{
        RestrictionType::EXECUTOR_HEALTH,
        RestrictionStatus::RELEASED
    };

    const auto released_restrictions = fixture.restriction_registry.queryRestrictions(released_health_query);

    RELIABLE_AGENT_RUNTIME_REQUIRE(released_restrictions.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(released_restrictions.front().version == 2);

    // Registry release must not itself authorize dispatch.
    const auto snapshot_after_release = fixture.runtime_controller->getOperationResult(operation_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(snapshot_after_release.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        snapshot_after_release->lifecycle_state ==
        LifecycleState::READY
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(snapshot_after_release->attempts.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        snapshot_after_release->attempts.front().status ==
        ExecutionStatus::NOT_STARTED
    );

    // A subsequent advancement obtains a fresh HEALTHY
    // observation. Only then may the original Operation dispatch.
    const auto resumed_advancement =
        fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!resumed_advancement.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(resumed_advancement.execution_results.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(resumed_advancement.verification_results.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        resumed_advancement.verification_results.front().outcome() ==
        verification::VerificationOutcome::MATCH
    );

    const auto final_snapshot =
        fixture.runtime_controller->getOperationResult(operation_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_snapshot.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        final_snapshot->lifecycle_state ==
        LifecycleState::COMPLETED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_snapshot->attempts.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        final_snapshot->attempts.front().status ==
        ExecutionStatus::SUCCEEDED
    );

    const auto final_quantity =
        fixture.simulator->inventoryQuantity(
            "SKU-1",
            "LOCATION-A"
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_quantity.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_quantity.value() == 7);
}


RELIABLE_AGENT_RUNTIME_TEST_CASE(runtime_executor_health_not_established_extends_cooldown)
{
    RuntimeFixture fixture{"warehouse.receive_stock"};

    fixture.simulator->setExecutorHealthStatus(execution::ExecutorHealthStatus::UNHEALTHY);

    const ActionProcessingResult processing_result =
        fixture.runtime_controller->processAction(
            makeReceiveIntent()
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        processing_result.status ==
        ActionProcessingStatus::PRE_EXECUTION_EVENT_PENDING
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(processing_result.operation_id.has_value());

    const OperationId operation_id = processing_result.operation_id.value();

    // Three consecutive UNHEALTHY observations trigger
    // executor-health restriction registration.
    for (int observation = 0; observation < 3; ++observation)
    {
        const auto advancement = fixture.runtime_controller->advancePendingOperations();

        RELIABLE_AGENT_RUNTIME_REQUIRE(!advancement.coordination_failure.has_value());

        RELIABLE_AGENT_RUNTIME_REQUIRE(advancement.execution_results.empty());
    }

    // Resolve the registration transaction.
    const auto registration_confirmation = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!registration_confirmation.coordination_failure.has_value());

    const RestrictionQuery active_health_query{
        RestrictionType::EXECUTOR_HEALTH,
        RestrictionStatus::ACTIVE
    };

    const auto initially_active =
        fixture.restriction_registry.queryRestrictions(
            active_health_query
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(initially_active.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(initially_active.front().version == 1);

    // Advance to the original cooldown deadline.
    fixture.clock.advanceBy(std::chrono::seconds{60});

    // NOT_ESTABLISHED must not be treated as HEALTHY.
    // The restriction must remain active and the cooldown
    // must be extended.
    fixture.simulator->setExecutorHealthStatus(execution::ExecutorHealthStatus::NOT_ESTABLISHED);

    const auto not_established_reassessment = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!not_established_reassessment.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(not_established_reassessment.execution_results.empty());

    const auto active_after_not_established =
        fixture.restriction_registry.queryRestrictions(
            active_health_query
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(active_after_not_established.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(active_after_not_established.front().version == 1);

    // A HEALTHY observation one second before the extended
    // deadline must not initiate release.
    fixture.clock.advanceBy(std::chrono::seconds{59});

    fixture.simulator->setExecutorHealthStatus(execution::ExecutorHealthStatus::HEALTHY);

    const auto before_extended_expiry = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!before_extended_expiry.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(before_extended_expiry.execution_results.empty());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        fixture.restriction_registry.queryRestrictions(
            active_health_query
        ).size() == 1
    );

    // At the extended deadline, HEALTHY permits Runtime
    // to initiate the Registry release transaction.
    fixture.clock.advanceBy(std::chrono::seconds{1});

    const auto release_initiation = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!release_initiation.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(release_initiation.execution_results.empty());

    // Resolve the pending release transaction.
    const auto release_confirmation = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!release_confirmation.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        fixture.restriction_registry.queryRestrictions(
            active_health_query
        ).empty()
    );

    const RestrictionQuery released_health_query{
        RestrictionType::EXECUTOR_HEALTH,
        RestrictionStatus::RELEASED
    };

    const auto released_restrictions =
        fixture.restriction_registry.queryRestrictions(
            released_health_query
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(released_restrictions.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(released_restrictions.front().version == 2);

    // Release confirmation alone must not authorize dispatch.
    const auto snapshot_after_release = fixture.runtime_controller->getOperationResult(operation_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(snapshot_after_release.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        snapshot_after_release->lifecycle_state ==
        LifecycleState::READY
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(snapshot_after_release->attempts.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        snapshot_after_release->attempts.front().status ==
        ExecutionStatus::NOT_STARTED
    );

    // A subsequent advancement obtains a fresh HEALTHY
    // observation and may resume the original Operation.
    const auto resumed_advancement = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!resumed_advancement.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(resumed_advancement.execution_results.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(resumed_advancement.verification_results.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        resumed_advancement.verification_results.front().outcome() ==
        verification::VerificationOutcome::MATCH
    );

    const auto final_snapshot = fixture.runtime_controller->getOperationResult(operation_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_snapshot.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        final_snapshot->lifecycle_state ==
        LifecycleState::COMPLETED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_snapshot->attempts.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        final_snapshot->attempts.front().status ==
        ExecutionStatus::SUCCEEDED
    );

    const auto final_quantity =
        fixture.simulator->inventoryQuantity(
            "SKU-1",
            "LOCATION-A"
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_quantity.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_quantity.value() == 7);
}


RELIABLE_AGENT_RUNTIME_TEST_CASE(runtime_executor_health_pending_release_is_retained)
{
    RuntimeFixture fixture{
        "warehouse.receive_stock",
        std::chrono::hours{1}
    };

    fixture.simulator->setExecutorHealthStatus(execution::ExecutorHealthStatus::UNHEALTHY);

    const ActionProcessingResult processing_result =
        fixture.runtime_controller->processAction(
            makeReceiveIntent()
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        processing_result.status ==
        ActionProcessingStatus::PRE_EXECUTION_EVENT_PENDING
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(processing_result.operation_id.has_value());

    const OperationId operation_id = processing_result.operation_id.value();

    // Trigger executor-health restriction registration.
    for (int observation = 0; observation < 3; ++observation)
    {
        const auto advancement = fixture.runtime_controller->advancePendingOperations();

        RELIABLE_AGENT_RUNTIME_REQUIRE(!advancement.coordination_failure.has_value());

        RELIABLE_AGENT_RUNTIME_REQUIRE(advancement.execution_results.empty());
    }

    // Resolve the registration transaction.
    const auto registration_confirmation = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!registration_confirmation.coordination_failure.has_value());

    const RestrictionQuery active_health_query{
        RestrictionType::EXECUTOR_HEALTH,
        RestrictionStatus::ACTIVE
    };

    const auto initially_active =
        fixture.restriction_registry.queryRestrictions(
            active_health_query
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(initially_active.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(initially_active.front().version == 1);

    const RestrictionId restriction_id = initially_active.front().restriction_id;

    // Reach the original 60-second cooldown deadline.
    fixture.clock.advanceBy(std::chrono::seconds{60});

    fixture.simulator->setExecutorHealthStatus(execution::ExecutorHealthStatus::HEALTHY);

    // Runtime initiates the Registry release.
    // The release event is queued after Logger processing
    // in this advancement, so it has not yet been appended.
    const auto release_initiation = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!release_initiation.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(release_initiation.execution_results.empty());

    // The Registry restriction must remain active until
    // the release event is confirmed appended.
    const auto active_after_release_initiation =
        fixture.restriction_registry.queryRestrictions(
            active_health_query
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(active_after_release_initiation.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(active_after_release_initiation.front().version == 1);

    // Activate the one-hour Event Logger cooldown only after
    // the release transaction has been submitted.
    fixture.cooldown.activate(fixture.clock.now());

    // First advancement: Logger cannot process the release event.
    const auto pending_release_first = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!pending_release_first.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(pending_release_first.append_attempt_result.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        pending_release_first.append_attempt_result->status ==
        EventAppendAttemptStatus::REJECTED_COOLDOWN
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(pending_release_first.restriction_resolution_result.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        pending_release_first.restriction_resolution_result
            ->unresolved_transactions.size() == 1
    );

    const auto& first_unresolved =
        pending_release_first.restriction_resolution_result
            ->unresolved_transactions.front();

    RELIABLE_AGENT_RUNTIME_REQUIRE(first_unresolved.restriction_id == restriction_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        first_unresolved.issue ==
        RestrictionEventTransactionIssue::PENDING
    );

    const EventId original_release_event_id = first_unresolved.event_id;

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        pending_release_first.restriction_resolution_result
            ->committed_event_ids.empty()
    );

    // The restriction remains active and unchanged.
    const auto active_after_first_pending =
        fixture.restriction_registry.queryRestrictions(
            active_health_query
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(active_after_first_pending.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(active_after_first_pending.front().version == 1);

    // Second advancement: the same transaction must remain pending.
    // Runtime must not submit another release event.
    const auto pending_release_second = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!pending_release_second.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(pending_release_second.append_attempt_result.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        pending_release_second.append_attempt_result->status ==
        EventAppendAttemptStatus::REJECTED_COOLDOWN
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(pending_release_second.restriction_resolution_result.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        pending_release_second.restriction_resolution_result
            ->unresolved_transactions.size() == 1
    );

    const auto& second_unresolved =
        pending_release_second.restriction_resolution_result
            ->unresolved_transactions.front();

    RELIABLE_AGENT_RUNTIME_REQUIRE(second_unresolved.restriction_id == restriction_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(second_unresolved.event_id == original_release_event_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        second_unresolved.issue ==
        RestrictionEventTransactionIssue::PENDING
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        pending_release_second.restriction_resolution_result
            ->committed_event_ids.empty()
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        fixture.restriction_registry.queryRestrictions(
            active_health_query
        ).size() == 1
    );

    // Reach the exact Event Logger cooldown deadline.
    fixture.clock.advanceBy(std::chrono::hours{1});

    // The original queued event can now be appended.
    const auto release_confirmation = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!release_confirmation.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(release_confirmation.append_attempt_result.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        release_confirmation.append_attempt_result->status ==
        EventAppendAttemptStatus::APPENDED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(release_confirmation.restriction_resolution_result.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        release_confirmation.restriction_resolution_result
            ->unresolved_transactions.empty()
    );

    const auto& committed_event_ids =
        release_confirmation.restriction_resolution_result
            ->committed_event_ids;

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        std::find(
            committed_event_ids.begin(),
            committed_event_ids.end(),
            original_release_event_id
        ) != committed_event_ids.end()
    );

    // Confirm the exact Registry state transition.
    RELIABLE_AGENT_RUNTIME_REQUIRE(
        fixture.restriction_registry.queryRestrictions(
            active_health_query
        ).empty()
    );

    const RestrictionQuery released_health_query{
        RestrictionType::EXECUTOR_HEALTH,
        RestrictionStatus::RELEASED
    };

    const auto released_restrictions =
        fixture.restriction_registry.queryRestrictions(
            released_health_query
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(released_restrictions.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(released_restrictions.front().restriction_id == restriction_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(released_restrictions.front().version == 2);

    // Release confirmation must not authorize dispatch immediately.
    const auto snapshot_after_release = fixture.runtime_controller->getOperationResult(operation_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(snapshot_after_release.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        snapshot_after_release->lifecycle_state ==
        LifecycleState::READY
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(snapshot_after_release->attempts.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        snapshot_after_release->attempts.front().status ==
        ExecutionStatus::NOT_STARTED
    );

    // A subsequent advancement obtains a fresh HEALTHY observation.
    const auto resumed_advancement = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!resumed_advancement.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(resumed_advancement.execution_results.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(resumed_advancement.verification_results.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        resumed_advancement.verification_results.front().outcome() ==
        verification::VerificationOutcome::MATCH
    );

    const auto final_snapshot = fixture.runtime_controller->getOperationResult(operation_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_snapshot.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        final_snapshot->lifecycle_state ==
        LifecycleState::COMPLETED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_snapshot->attempts.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        final_snapshot->attempts.front().status ==
        ExecutionStatus::SUCCEEDED
    );

    const auto final_quantity =
        fixture.simulator->inventoryQuantity(
            "SKU-1",
            "LOCATION-A"
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_quantity.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_quantity.value() == 7);
}

RELIABLE_AGENT_RUNTIME_TEST_CASE(runtime_pre_execution_event_terminal_failure_blocks_execution)
{
    ConflictingEventStorage failing_storage;

    RuntimeFixture fixture{
        "warehouse.receive_stock",
        GlobalCooldownController::CooldownDuration::zero(),
        &failing_storage
    };

    const auto initial_quantity =
        fixture.simulator->inventoryQuantity(
            "SKU-1",
            "LOCATION-A"
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(initial_quantity.has_value());
    RELIABLE_AGENT_RUNTIME_REQUIRE(initial_quantity.value() == 5);

    // Submit a valid action.
    const ActionProcessingResult processing_result =
        fixture.runtime_controller->processAction(
            makeReceiveIntent()
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        processing_result.status ==
        ActionProcessingStatus::PRE_EXECUTION_EVENT_PENDING
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(processing_result.operation_id.has_value());

    const OperationId operation_id = processing_result.operation_id.value();

    // The Operation exists, but its execution barrier is not yet
    // confirmed.
    const auto initial_snapshot = fixture.runtime_controller->getOperationResult(operation_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(initial_snapshot.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(initial_snapshot->lifecycle_state == LifecycleState::READY);

    RELIABLE_AGENT_RUNTIME_REQUIRE(initial_snapshot->attempts.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        initial_snapshot->attempts.front().status ==
        ExecutionStatus::NOT_STARTED
    );

    // The real Event Logger attempts the append. The injected
    // storage reports a terminal event-ID conflict.
    const AdvancePendingOperationsResult advancement_result = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!advancement_result.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(advancement_result.append_attempt_result.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        advancement_result.append_attempt_result->status ==
        EventAppendAttemptStatus::EVENT_ID_CONFLICT
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(failing_storage.append_calls == 1);

    // The failed barrier must not authorize execution.
    RELIABLE_AGENT_RUNTIME_REQUIRE(advancement_result.execution_results.empty());

    RELIABLE_AGENT_RUNTIME_REQUIRE(advancement_result.verification_results.empty());

    RELIABLE_AGENT_RUNTIME_REQUIRE(advancement_result.barriers.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        advancement_result.barriers.front().state ==
        PreExecutionBarrierState::TERMINAL_FAILURE
    );

    // The Operation must be terminally failed.
    const auto final_snapshot = fixture.runtime_controller->getOperationResult(operation_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_snapshot.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_snapshot->lifecycle_state == LifecycleState::FAILED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_snapshot->failure_kind.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        final_snapshot->failure_kind.value() ==
        OperationFailureKind::PRE_EXECUTION_EVENT_APPEND_FAILURE
    );

    // The initial Attempt must remain untouched.
    RELIABLE_AGENT_RUNTIME_REQUIRE(final_snapshot->attempts.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        final_snapshot->attempts.front().status ==
        ExecutionStatus::NOT_STARTED
    );

    // No environment side effect may have occurred.
    const auto final_quantity =
        fixture.simulator->inventoryQuantity(
            "SKU-1",
            "LOCATION-A"
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_quantity.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(final_quantity.value() == 5);
}

RELIABLE_AGENT_RUNTIME_TEST_CASE(runtime_late_authoritative_resolution_preserves_original_operation_and_attempt)
{
    std::shared_ptr<DelayedAuthoritativeWarehouseExecutionPort> delayed_execution_port;

    RuntimeFixture fixture{
        "warehouse.receive_stock",
        GlobalCooldownController::CooldownDuration::zero(),
        nullptr,
        [&delayed_execution_port](
            warehouse::WarehouseSimulator& simulator)
            -> std::shared_ptr<execution::EnvironmentExecutionPort>
        {
            delayed_execution_port =
                std::make_shared<DelayedAuthoritativeWarehouseExecutionPort>(
                    simulator);

            return delayed_execution_port;
        }
    };

    RELIABLE_AGENT_RUNTIME_REQUIRE(delayed_execution_port != nullptr);

    const ActionProcessingResult processing_result = fixture.runtime_controller->processAction(makeReceiveIntent());

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        processing_result.status ==
        ActionProcessingStatus::PRE_EXECUTION_EVENT_PENDING);

    RELIABLE_AGENT_RUNTIME_REQUIRE(processing_result.operation_id.has_value());

    const OperationId operation_id = processing_result.operation_id.value();

    // The pre-execution barrier is processed and the actual Warehouse
    // action executes. The adapter deliberately reports PENDING.
    const AdvancePendingOperationsResult dispatch_result = fixture.runtime_controller->advancePendingOperations();

    RELIABLE_AGENT_RUNTIME_REQUIRE(!dispatch_result.coordination_failure.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(dispatch_result.execution_results.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        dispatch_result.execution_results.front().outcome() ==
        execution::ExecutionOutcome::PENDING);

    RELIABLE_AGENT_RUNTIME_REQUIRE(dispatch_result.verification_results.empty());

    RELIABLE_AGENT_RUNTIME_REQUIRE(delayed_execution_port->executionCallCount() == 1);

    const auto pending_snapshot = fixture.runtime_controller->getOperationResult(operation_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(pending_snapshot.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(pending_snapshot->lifecycle_state == LifecycleState::RECONCILING);

    RELIABLE_AGENT_RUNTIME_REQUIRE(pending_snapshot->attempts.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(pending_snapshot->attempts.front().status == ExecutionStatus::PENDING);

    const AttemptId original_attempt_id = pending_snapshot->attempts.front().attempt_id;

    const std::uint32_t original_attempt_number = pending_snapshot->attempts.front().attempt_number;

    // The simulator has genuinely performed the action, even though
    // Runtime has not yet received its authoritative result.
    const auto quantity_after_execution = fixture.simulator->inventoryQuantity("SKU-1", "LOCATION-A");

    RELIABLE_AGENT_RUNTIME_REQUIRE(quantity_after_execution.has_value());
    RELIABLE_AGENT_RUNTIME_REQUIRE(quantity_after_execution.value() == 7);

    // Exhaust the configured three-query reconciliation budget.
    bool reached_unresolved = false;

    for (int advancement = 0; advancement < 6; ++advancement)
    {
        const auto snapshot = fixture.runtime_controller->getOperationResult(operation_id);

        RELIABLE_AGENT_RUNTIME_REQUIRE(snapshot.has_value());

        if (snapshot->lifecycle_state == LifecycleState::UNRESOLVED)
        {
            reached_unresolved = true;
            break;
        }

        const AdvancePendingOperationsResult result = fixture.runtime_controller->advancePendingOperations();

        RELIABLE_AGENT_RUNTIME_REQUIRE(!result.coordination_failure.has_value());
    }

    RELIABLE_AGENT_RUNTIME_REQUIRE(reached_unresolved);

    RELIABLE_AGENT_RUNTIME_REQUIRE(delayed_execution_port->queryCallCount() == 3);

    RELIABLE_AGENT_RUNTIME_REQUIRE(delayed_execution_port->executionCallCount() == 1);

    const auto unresolved_snapshot = fixture.runtime_controller->getOperationResult(operation_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(unresolved_snapshot.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(unresolved_snapshot->lifecycle_state == LifecycleState::UNRESOLVED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(unresolved_snapshot->attempts.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(unresolved_snapshot->attempts.front().operation_id == operation_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(unresolved_snapshot->attempts.front().attempt_id == original_attempt_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(unresolved_snapshot->attempts.front().attempt_number == original_attempt_number);

    RELIABLE_AGENT_RUNTIME_REQUIRE(unresolved_snapshot->attempts.front().status == ExecutionStatus::PENDING);

    // The trusted adapter releases the genuine result retained from
    // the original execution.
    execution::AuthoritativeExecutionUpdate authoritative_update = delayed_execution_port->releaseAuthoritativeUpdate();

    const LateResolutionResult late_resolution_result =
        fixture.runtime_controller->resolveUnresolvedOperation(
            authoritative_update);

    RELIABLE_AGENT_RUNTIME_REQUIRE(late_resolution_result.status == LateResolutionStatus::PROCESSED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(late_resolution_result.reason == LateResolutionReason::NONE);

    RELIABLE_AGENT_RUNTIME_REQUIRE(late_resolution_result.operation_id == operation_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(late_resolution_result.attempt_id == original_attempt_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(late_resolution_result.resulting_lifecycle_state.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(late_resolution_result.resulting_lifecycle_state.value() == LifecycleState::COMPLETED);

    const auto completed_snapshot = fixture.runtime_controller->getOperationResult(operation_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(completed_snapshot.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(completed_snapshot->operation_id == operation_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(completed_snapshot->lifecycle_state == LifecycleState::COMPLETED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(completed_snapshot->attempts.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(completed_snapshot->attempts.front().operation_id == operation_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(completed_snapshot->attempts.front().attempt_id == original_attempt_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(completed_snapshot->attempts.front().attempt_number == original_attempt_number);

    RELIABLE_AGENT_RUNTIME_REQUIRE(completed_snapshot->attempts.front().status == ExecutionStatus::SUCCEEDED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(completed_snapshot->attempts.front().verification_outcome.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(completed_snapshot->attempts.front().verification_outcome.value() == verification::VerificationOutcome::MATCH);

    // Late resolution must not restart automatic reconciliation or
    // execute the original Attempt again.
    for (int advancement = 0; advancement < 8; ++advancement)
    {
        const AdvancePendingOperationsResult result = fixture.runtime_controller->advancePendingOperations();

        RELIABLE_AGENT_RUNTIME_REQUIRE(!result.coordination_failure.has_value());
    }

    RELIABLE_AGENT_RUNTIME_REQUIRE(delayed_execution_port->executionCallCount() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(delayed_execution_port->queryCallCount() == 3);

    // Verify the terminal late-resolution warning.
    bool warning_found = false;

    const auto event_history = fixture.storage.getSnapshot();

    for (const EventRecord& record : event_history)
    {
        const auto* warning =
            std::get_if<LateResolutionWarningEvent>(
                &record.getEvent().getData().payload);

        if (warning == nullptr)
        {
            continue;
        }

        if (warning->operation_id == operation_id && warning->attempt_id == original_attempt_id)
        {
            RELIABLE_AGENT_RUNTIME_REQUIRE(warning->attempt_number == original_attempt_number);

            RELIABLE_AGENT_RUNTIME_REQUIRE(warning->execution_outcome == execution::ExecutionOutcome::CONFIRMED_SUCCESS);

            RELIABLE_AGENT_RUNTIME_REQUIRE(warning->verification_outcome == verification::VerificationOutcome::MATCH);

            RELIABLE_AGENT_RUNTIME_REQUIRE(warning->resulting_lifecycle_state == LifecycleState::COMPLETED);

            warning_found = true;
            break;
        }
    }

    RELIABLE_AGENT_RUNTIME_REQUIRE(warning_found);

    // The late-resolution cooldown remains an independent restriction.
    const RestrictionQuery active_cooldown_query{
        RestrictionType::COOLDOWN,
        RestrictionStatus::ACTIVE
    };

    const auto active_cooldowns = fixture.restriction_registry.queryRestrictions(active_cooldown_query);

    RELIABLE_AGENT_RUNTIME_REQUIRE(active_cooldowns.size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(active_cooldowns.front().expires_at.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(active_cooldowns.front().expires_at.value() == fixture.clock.now() + std::chrono::seconds{30});
}
