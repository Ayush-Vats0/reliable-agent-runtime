#include <chrono>
#include <cstdint>
#include <optional>
#include <type_traits>
#include <utility>

#include "runtime/clock/clock.hpp"
#include "runtime/execution/action_executor.hpp"
#include "runtime/execution/execution_result.hpp"
#include "runtime/operation/operation_id.hpp"
#include "runtime/operation/attempt_id.hpp"

#include "runtime/recovery/reconciliation_configuration.hpp"
#include "runtime/recovery/reconciliation_configuration_validation_result.hpp"
#include "runtime/recovery/reconciliation_configuration_validator.hpp"
#include "runtime/recovery/reconciliation_context.hpp"
#include "runtime/recovery/reconciliation_result.hpp"
#include "runtime/recovery/reconciliation_coordinator.hpp"

namespace
{

using namespace runtime::recovery;

// Configuration contract.

static_assert(std::is_constructible_v<ReconciliationConfiguration, std::uint32_t, std::chrono::milliseconds>,
    "ReconciliationConfiguration must accept both configured limits.");

static_assert(std::is_same_v<decltype(std::declval<const ReconciliationConfiguration&>().maximumQueries()), std::uint32_t>, "maximumQueries() must return uint32_t.");

static_assert(std::is_same_v<decltype(std::declval<const ReconciliationConfiguration&>().maximumProcessingDuration()), std::chrono::milliseconds>,
    "maximumProcessingDuration() must return milliseconds.");

// Configuration validation contract.

using ReconciliationValidatorSignature = ReconciliationConfigurationValidationResult (*)(const ReconciliationConfiguration&);

static_assert(std::is_same_v<decltype(&ReconciliationConfigurationValidator::validate), ReconciliationValidatorSignature>,
    "Reconciliation configuration validator signature must remain stable.");

// Context contract.

static_assert(
    std::is_constructible_v<
        ReconciliationContext,
        const runtime::OperationId&,
        const runtime::AttemptId&,
        std::uint32_t,
        runtime::TimePoint
    >,
    "ReconciliationContext must accept exact attempt identity and tracking data.");

// Result contract.

static_assert(std::is_enum_v<ReconciliationDisposition>, "ReconciliationDisposition must remain an enum.");

static_assert(std::is_same_v<decltype(std::declval<const ReconciliationResult&>().executionResult()), const std::optional<runtime::execution::ExecutionResult>&>,
    "ReconciliationResult must expose its execution result as a const optional reference.");

static_assert(std::is_same_v<decltype(std::declval<const ReconciliationResult&>().queryPerformed()), bool>, "queryPerformed() must return bool.");

static_assert(
    !std::is_constructible_v<
        ReconciliationResult,
        ReconciliationDisposition,
        std::optional<runtime::execution::ExecutionResult>,
        bool
    >, "ReconciliationResult must not expose unrestricted public construction.");

// Coordinator contract.

static_assert(
    std::is_constructible_v<
        ReconciliationCoordinator,
        const ReconciliationConfiguration&,
        runtime::execution::ActionExecutor&,
        const runtime::IClock&
    >, "ReconciliationCoordinator must accept configuration, executor and clock.");

using ReconciliationMethodSignature = ReconciliationResult (ReconciliationCoordinator::*)(const ReconciliationContext&) const;

static_assert(std::is_same_v<decltype(&ReconciliationCoordinator::reconcile), ReconciliationMethodSignature>,
    "ReconciliationCoordinator::reconcile signature must remain stable.");

}
