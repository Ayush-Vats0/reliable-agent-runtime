#ifndef APP_APPLICATION_HPP
#define APP_APPLICATION_HPP

#include "runtime/admission_control/admission_controller.hpp"
#include "runtime/admission_control/policy_configuration.hpp"
#include "runtime/admission_control/policy_type_catalogue.hpp"
#include "runtime/clock/clock.hpp"
#include "runtime/event_logger/event_logger.hpp"
#include "runtime/event_logger/global_cooldown_controller.hpp"
#include "runtime/event_logger/in_memory_event_storage.hpp"
#include "runtime/environment/environment_integration.hpp"
#include "runtime/execution/action_executor.hpp"
#include "runtime/operation_registry/operation_registry.hpp"
#include "runtime/recovery/recovery_policy_configuration.hpp"
#include "runtime/recovery/reconciliation_configuration.hpp"
#include "runtime/restriction_registry/restriction_registry.hpp"
#include "runtime/runtime_controller/runtime_controller.hpp"
#include "runtime/simulated_environment/warehouse_environment_integration_factory.hpp"
#include "runtime/simulated_environment/warehouse_simulator.hpp"
#include "infrastructure/steady_clock.hpp"
#include "infrastructure/sequential_identifier_provider.hpp"
#include "infrastructure/sequential_event_id_provider.hpp"
#include "runtime_application_interface.hpp"
#include <memory>
#include <chrono>

namespace app
{

class Application final
{
public:
    Application();

    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    Application(Application&&) = delete;
    Application& operator=(Application&&) = delete;

    void run();

private:
    // Foundational infrastructure
    SteadyClock clock_;
    SequentialIdentifierProvider identifier_provider_;
    SequentialEventIdProvider event_id_provider_;

    // Event infrastructure
    runtime::InMemoryEventStorage event_storage_;
    runtime::GlobalCooldownController cooldown_controller_;
    runtime::EventLogger event_logger_;

    // Runtime services
    runtime::RestrictionRegistry restriction_registry_;
    runtime::AdmissionController admission_controller_;
    runtime::OperationRegistry operation_registry_;

    // Warehouse environment
    std::shared_ptr<runtime::warehouse::WarehouseSimulator> warehouse_simulator_;

    std::shared_ptr<const runtime::environment::EnvironmentIntegration> environment_integration_;

    // Read-only view for future application-level inspection
    std::shared_ptr<const runtime::warehouse::WarehouseSimulator> warehouse_simulator_view_;

    // Borrows the execution port from EnvironmentIntegration
    std::unique_ptr<runtime::execution::ActionExecutor> action_executor_;

    // Runtime configuration
    runtime::recovery::RecoveryPolicyConfiguration recovery_configuration_{3U};

    runtime::recovery::ReconciliationConfiguration reconciliation_configuration_{3U, std::chrono::milliseconds{1000}};

    // Constructed last; destroyed first
    std::unique_ptr<runtime::RuntimeController> runtime_controller_;

    // Constructed after Runtime Controller; destroyed before it.
    std::unique_ptr<RuntimeApplicationInterface> runtime_interface_;
};

} // namespace app

#endif // APP_APPLICATION_HPP
