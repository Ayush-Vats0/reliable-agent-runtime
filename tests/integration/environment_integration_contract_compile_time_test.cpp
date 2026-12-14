#include <memory>
#include <type_traits>
#include <utility>
#include "runtime/environment/environment_integration.hpp"
#include "runtime/environment/environment_validator.hpp"
#include "runtime/execution/environment_execution_port.hpp"
#include "runtime/execution/action_executor.hpp"
#include "runtime/verification/environment_verifier.hpp"
#include "runtime/simulated_environment/warehouse_environment_integration_factory.hpp"
#include "runtime/simulated_environment/warehouse_simulator.hpp"
#include "runtime/runtime_controller/runtime_controller.hpp"

namespace
{

using runtime::environment::EnvironmentIntegration;
using runtime::environment::EnvironmentValidator;
using runtime::execution::EnvironmentExecutionPort;
using runtime::execution::ActionExecutor;
using runtime::verification::EnvironmentVerifier;
using runtime::warehouse::WarehouseEnvironmentIntegrationFactory;
using runtime::warehouse::WarehouseSimulator;
using runtime::RuntimeController;

// EnvironmentIntegration must not be publicly constructible.
static_assert(!std::is_default_constructible_v<EnvironmentIntegration>);

static_assert(!std::is_copy_constructible_v<EnvironmentIntegration>, "EnvironmentIntegration must not be copy constructible.");
static_assert(!std::is_copy_assignable_v<EnvironmentIntegration>);

static_assert(!std::is_move_constructible_v<EnvironmentIntegration>);
static_assert(!std::is_move_assignable_v<EnvironmentIntegration>);

// External callers must not be able to assemble arbitrary capability bundles.
static_assert(!std::is_constructible_v<EnvironmentIntegration, std::shared_ptr<void>, std::shared_ptr<const EnvironmentValidator>,
    std::shared_ptr<EnvironmentExecutionPort>, std::shared_ptr<const EnvironmentVerifier>>);

// Verify the aggregate's public capability accessors.
static_assert(std::is_same_v<decltype(std::declval<const EnvironmentIntegration&>().validator()), const EnvironmentValidator&>);

static_assert(std::is_same_v<decltype(std::declval<const EnvironmentIntegration&>().executionPort()), EnvironmentExecutionPort&>);

static_assert(std::is_same_v<decltype(std::declval<const EnvironmentIntegration&>().verifier()), const EnvironmentVerifier&>);

// Verify the Warehouse factory's public creation contract.
using ExpectedInjectedFactorySignature = std::shared_ptr<const EnvironmentIntegration> (*)(std::shared_ptr<WarehouseSimulator>,
      std::shared_ptr<EnvironmentExecutionPort>);

static_assert(std::is_same_v<decltype(&WarehouseEnvironmentIntegrationFactory::createWithExecutionPort), ExpectedInjectedFactorySignature>);

// RuntimeController must accept the aggregate as shared ownership.
static_assert(std::is_constructible_v<
        RuntimeController,
        std::shared_ptr<const EnvironmentIntegration>,
        runtime::IEventLoggerRuntimeService&,
        runtime::RestrictionRegistry&,
        runtime::AdmissionController&,
        runtime::OperationRegistry&,
        ActionExecutor&,
        runtime::IClock&,
        runtime::IdentifierProvider&,
        runtime::recovery::RecoveryPolicyConfiguration const&,
        runtime::recovery::ReconciliationConfiguration const&
        >,
        "RuntimeController must accept the EnvironmentIntegration and Event Logger services.");

// ActionExecutor's binding check must be read-only and noexcept.
static_assert(std::is_same_v<decltype(std::declval<const ActionExecutor&>().isBoundTo(std::declval<const EnvironmentExecutionPort&>())), bool>);

static_assert(noexcept(std::declval<const ActionExecutor&>().isBoundTo(std::declval<const EnvironmentExecutionPort&>())));

} // namespace
