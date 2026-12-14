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
    if (!simulator)
    {
        throw runtime::environment::EnvironmentIntegrationConfigurationError("Cannot create Warehouse environment integration: simulator is null.");
    }

    auto execution_port = std::make_shared<WarehouseExecutionPort>(*simulator);

    return createWithExecutionPort(std::move(simulator), std::move(execution_port));
}

std::shared_ptr<const runtime::environment::EnvironmentIntegration> WarehouseEnvironmentIntegrationFactory::createWithExecutionPort(
std::shared_ptr<WarehouseSimulator> simulator, std::shared_ptr<runtime::execution::EnvironmentExecutionPort> execution_port)
{

     using runtime::environment::EnvironmentIntegration;
     using runtime::environment::EnvironmentIntegrationConfigurationError;

     if (!simulator)
     {
         throw EnvironmentIntegrationConfigurationError("Cannot create Warehouse environment integration: simulator is null.");
     }

     if (!execution_port)
     {
        throw EnvironmentIntegrationConfigurationError("Cannot create Warehouse environment integration: execution port is null.");
     }

     auto validator = std::make_shared<WarehouseEnvironmentValidator>(*simulator);

     auto verifier = std::make_shared<WarehouseEnvironmentVerifier>();

     return std::shared_ptr<const EnvironmentIntegration>(new EnvironmentIntegration(std::move(simulator), std::move(validator), std::move(execution_port),
            std::move(verifier)));
}

} // namespace runtime::warehouse
