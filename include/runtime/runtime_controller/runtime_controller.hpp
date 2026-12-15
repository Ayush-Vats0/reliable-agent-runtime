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
#include "runtime/execution/authoritative_execution_update.hpp"
#include "runtime/runtime_controller/late_resolution_result.hpp"
#include "runtime/runtime_controller/late_resolution_reason.hpp"
#include "runtime/event_logger/pending_event.hpp"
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
        const recovery::ReconciliationConfiguration& reconciliation_configuration,
        std::uint32_t executor_health_unhealthy_observation_threshold = 3U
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

    [[nodiscard]]
    LateResolutionResult resolveUnresolvedOperation(const execution::AuthoritativeExecutionUpdate& update);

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

    struct LateResolutionValidation final
    {
        LateResolutionReason reason;

        bool coordination_hold_required;

        const Operation* operation;
    };

    enum class LateResolutionWarningState
    {
        SUBMISSION_REQUIRED,
        APPEND_PENDING,
        APPEND_CONFIRMED,
        TERMINAL_FAILURE,
        LOGGER_STATE_ERROR
    };

    struct PendingLateResolutionWarning final
    {
        PendingEvent event;

        LateResolutionWarningState state{LateResolutionWarningState::SUBMISSION_REQUIRED};
    };

        enum class AttemptDispositionEventState
    {
        SUBMISSION_REQUIRED,
        APPEND_PENDING,
        APPEND_CONFIRMED,
        TERMINAL_FAILURE,
        LOGGER_STATE_ERROR
    };

    struct PendingAttemptDispositionEvent final
    {
        PendingEvent event;

        AttemptDispositionEventState state{
            AttemptDispositionEventState::SUBMISSION_REQUIRED
        };
    };

        enum class LateResolutionCooldownState
    {
        REGISTRATION_REQUIRED,
        REGISTRATION_PENDING,
        REGISTERED,
        REGISTRATION_FAILED
    };

    struct LateResolutionCooldownRecord final
    {
        RestrictionId restriction_id;
        TimePoint expires_at;

        LateResolutionCooldownState state{LateResolutionCooldownState::REGISTRATION_REQUIRED};
    };

    enum class UnresolvedOperationHoldReleaseState
    {
         NOT_REQUESTED,
         RELEASE_PENDING
    };

    enum class ExecutorHealthRestrictionState
    {
         INACTIVE,
         REGISTRATION_REQUIRED,
         REGISTRATION_PENDING,
         ACTIVE,
         RELEASE_PENDING,
         REGISTRATION_FAILED,
         RELEASE_FAILED
    };

    enum class RegisteredOperationScanResult
    {
         CLEAR,
         UNRESOLVED_OPERATION_PRESENT,
         INVARIANT_FAILURE
    };

    enum class UnresolvedOperationHoldReleaseValidationResult
    {
         READY,
         DEFERRED,
         INVARIANT_FAILURE
    };

    [[nodiscard]]
    LateResolutionValidation validateLateResolutionUpdate(const execution::AuthoritativeExecutionUpdate& update) const;

    [[nodiscard]]
    bool ensureLateResolutionCooldown(const OperationId& operation_id);

    [[nodiscard]]
    bool advanceLateResolutionCooldowns(const RestrictionEventTransactionResolutionResult& resolution);

    [[nodiscard]]
    RegisteredOperationScanResult scanRegisteredOperationsForUnresolved() const noexcept;

    [[nodiscard]]
    UnresolvedOperationHoldReleaseValidationResult validateUnresolvedOperationHoldRelease(const RestrictionEventTransactionResolutionResult& resolution) const noexcept;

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
    UnresolvedOperationHoldReleaseState unresolved_operation_hold_release_state_{UnresolvedOperationHoldReleaseState::NOT_REQUESTED};
    std::optional<std::uint64_t> unresolved_operation_hold_release_expected_version_{};
    bool unresolved_operation_hold_active_{false};
    std::optional<RestrictionId> unresolved_operation_restriction_id_{};
    std::map<std::string, PendingLateResolutionWarning> pending_late_resolution_warnings_;
     // One retained disposition event per Operation/Attempt identity.
    // APPEND_CONFIRMED records remain retained as deduplication
    // evidence for the lifetime of the RuntimeController.
    std::map<std::string, PendingAttemptDispositionEvent> pending_attempt_disposition_events_;
    std::deque<std::string> pending_late_resolution_warning_order_;
    // One Registry restriction per terminal late-resolved Operation.
    // The local deadline independently enforces the cooldown while
    // Registry registration is pending.
    std::map<std::string, LateResolutionCooldownRecord> late_resolution_cooldowns_;
    std::optional<TimePoint> late_resolution_cooldown_until_{};
    // Consecutive explicit UNHEALTHY observations.
    // Reset only by an explicit HEALTHY observation.
    std::uint32_t consecutive_unhealthy_executor_observations_{0};

    // Local fail-closed dispatch block. This can become active
    // before the Registry restriction reaches its threshold.
    bool executor_health_dispatch_blocked_{false};

    ExecutorHealthRestrictionState executor_health_restriction_state_{ExecutorHealthRestrictionState::INACTIVE};

    // One stable ID per executor-health restriction lifecycle.
    std::optional<RestrictionId> executor_health_restriction_id_{};

    // Runtime-owned 60-second reassessment deadline.
    std::optional<TimePoint> executor_health_cooldown_until_{};

    // Version captured before beginning a Registry release.
    // The release authorization must be bound to this version.
    std::optional<std::uint64_t> executor_health_release_expected_version_{};

    // Configurable number of consecutive explicit UNHEALTHY
    // observations required to register the health restriction.
    const std::uint32_t executor_health_unhealthy_observation_threshold_;

    [[nodiscard]]
    RestrictionRegistrationResult activateRuntimeCoordinationHold(const std::string& reason);

    void activateUnresolvedOperationHold(const OperationId& operation_id, const AttemptId& attempt_id) noexcept;

    void advanceUnresolvedOperationHoldRelease(const RestrictionEventTransactionResolutionResult& resolution) noexcept;

    void advanceExecutorHealthRestriction(const RestrictionEventTransactionResolutionResult& resolution) noexcept;
};

} // namespace runtime

#endif // RUNTIME_RUNTIME_CONTROLLER_HPP
