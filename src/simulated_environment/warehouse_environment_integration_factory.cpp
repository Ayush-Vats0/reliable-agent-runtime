#include "runtime/simulated_environment/warehouse_environment_integration_factory.hpp"

#include <memory>
#include <utility>

#include "runtime/environment/environment_integration_configuration_error.hpp"
#include "runtime/simulated_environment/warehouse_environment_validator.hpp"
#include "runtime/simulated_environment/warehouse_execution_port.hpp"
#include "runtime/simulated_environment/warehouse_environment_verifier.hpp"

namespace runtime::warehouse
{

std::shared_ptr<const runtime::environment::EnvironmentIntegration> WarehouseEnvironmentIntegrationFactory::create(std::shared_ptr<WarehouseSimulator> simulator)
{
    using runtime::environment::EnvironmentIntegration;
    using runtime::environment::EnvironmentIntegrationConfigurationError;

    if (!simulator)
    {
        throw EnvironmentIntegrationConfigurationError("Cannot create Warehouse environment integration: simulator is null.");
    }

    // Both components borrow references to this exact simulator instance.
    auto validator = std::make_shared<WarehouseEnvironmentValidator>(*simulator);

    auto execution_port = std::make_shared<WarehouseExecutionPort>(*simulator);

    // The verifier consumes evidence and does not borrow the simulator.
    auto verifier = std::make_shared<WarehouseEnvironmentVerifier>();

    // The aggregate constructor is private. This factory is its friend,
    // so construct it directly rather than through std::make_shared.
    return std::shared_ptr<const EnvironmentIntegration>(new EnvironmentIntegration(std::move(simulator), std::move(validator), std::move(execution_port),
            std::move(verifier)));
}

} // namespace runtime::warehouse
