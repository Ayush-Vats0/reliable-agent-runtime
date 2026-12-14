#pragma once

#include <memory>

#include "runtime/environment/environment_integration.hpp"
#include "runtime/simulated_environment/warehouse_simulator.hpp"
#include "runtime/execution/environment_execution_port.hpp"

namespace runtime::warehouse
{

class WarehouseEnvironmentIntegrationFactory final
{
public:
    [[nodiscard]]
    static std::shared_ptr<const runtime::environment::EnvironmentIntegration> create(std::shared_ptr<WarehouseSimulator> simulator);

    [[nodiscard]]
    static std::shared_ptr<const runtime::environment::EnvironmentIntegration>
    createWithExecutionPort(std::shared_ptr<WarehouseSimulator> simulator, std::shared_ptr<runtime::execution::EnvironmentExecutionPort> execution_port);
};

} // namespace runtime::warehouse
