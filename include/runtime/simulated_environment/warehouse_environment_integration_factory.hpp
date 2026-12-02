#pragma once

#include <memory>

#include "runtime/environment/environment_integration.hpp"
#include "runtime/simulated_environment/warehouse_simulator.hpp"

namespace runtime::warehouse
{

class WarehouseEnvironmentIntegrationFactory final
{
public:
    [[nodiscard]]
    static std::shared_ptr<const runtime::environment::EnvironmentIntegration> create(std::shared_ptr<WarehouseSimulator> simulator);
};

} // namespace runtime::warehouse
