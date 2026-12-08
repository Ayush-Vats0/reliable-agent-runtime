#ifndef RUNTIME_RUNTIME_CONTROLLER_HPP
#define RUNTIME_RUNTIME_CONTROLLER_HPP

#include "runtime/environment/environment_integration.hpp"
#include "runtime/runtime_controller/identifier_provider.hpp"
#include "runtime/admission_control/admission_controller.hpp"
#include "runtime/clock/clock.hpp"
#include "runtime/execution/action_executor.hpp"
#include "runtime/operation_registry/operation_registry.hpp"
#include "runtime/restriction_registry/restriction_registry.hpp"
#include "runtime/common/action_intent.hpp"
#include "runtime/runtime_controller/action_processing_result.hpp"
#include "runtime/event_logger/event_logger_runtime_service.hpp"
#include "runtime/runtime_controller/pending_pre_execution_barrier.hpp"
#include "runtime/runtime_controller/advance_pending_operations_result.hpp"
#include "runtime/restriction_registry/restriction_id.hpp"
#include "runtime/operation/operation_snapshot.hpp"
#include "runtime/recovery/recovery_policy.hpp"
#include "runtime/recovery/reconciliation_coordinator.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <deque>
#include <memory>
#include <map>

namespace runtime
{

class RuntimeController final
{
public:
    RuntimeController(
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
    );

    [[nodiscard]]
    std::optional<OperationSnapshot> getOperationResult(const OperationId& operation_id) const;

    RuntimeController(const RuntimeController&) = delete;
    RuntimeController& operator=(const RuntimeController&) = delete;

    RuntimeController(RuntimeController&&) = delete;
    RuntimeController& operator=(RuntimeController&&) = delete;

    [[nodiscard]]
    ActionProcessingResult processAction(const ActionIntent& intent);

    [[nodiscard]]
    AdvancePendingOperationsResult advancePendingOperations();

private:

    struct OperationProcessingRecord
    {
       TimePoint processing_started_at;

       // Cumulative across the lifetime of this logical Operation,
       // not reset when a retry creates a new AttemptId.
       std::uint32_t reconciliation_queries_performed{0};

       // Identifies the exact attempt currently being reconciled.
       std::optional<AttemptId> reconciliation_attempt_id{};

       // Prevents automatic reconciliation from restarting after
       // its configured query or processing-time budget is exhausted.
       bool automatic_reconciliation_exhausted{false};
    };

    std::shared_ptr<const environment::EnvironmentIntegration> environment_integration_;
    IEventLoggerRuntimeService& event_logger_service_;
    std::unordered_map<std::string, PendingPreExecutionBarrier> pending_pre_execution_barriers_;
    std::deque<std::string> pending_barrier_order_;
    RestrictionRegistry& restriction_registry_;
    AdmissionController& admission_controller_;
    OperationRegistry& operation_registry_;
    execution::ActionExecutor& action_executor_;
    IClock& clock_;
    IdentifierProvider& identifier_provider_;
    recovery::RecoveryPolicy recovery_policy_;
    recovery::ReconciliationCoordinator reconciliation_coordinator_;
    std::map<std::string, OperationProcessingRecord> operation_processing_records_;
    bool runtime_coordination_hold_active_{false};
    std::optional<RestrictionId> runtime_coordination_restriction_id_{};
    bool unresolved_operation_hold_active_{false};
    std::optional<RestrictionId> unresolved_operation_restriction_id_{};

    [[nodiscard]]
    RestrictionRegistrationResult activateRuntimeCoordinationHold(const std::string& reason);

    void activateUnresolvedOperationHold(const OperationId& operation_id, const AttemptId& attempt_id) noexcept;
};

} // namespace runtime

#endif // RUNTIME_RUNTIME_CONTROLLER_HPP
