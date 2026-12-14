#include "test_runner.hpp"

#include "runtime/simulated_environment/warehouse_simulator.hpp"
#include "runtime/simulated_environment/warehouse_action_payloads.hpp"
#include "runtime/simulated_environment/warehouse_simulation_result.hpp"
#include "runtime/execution/execution_effect_disposition.hpp"

RELIABLE_AGENT_RUNTIME_TEST_CASE(warehouse_receive_stock_and_capacity_enforcement)
{
    using namespace runtime::warehouse;
    using runtime::execution::ExecutionEffectDisposition;

    WarehouseSimulator simulator(
        {"SKU-1"},
        {{"LOCATION-A", 10}},
        {{"SKU-1", "LOCATION-A", 5}}
    );

    // Verify initial state.
    RELIABLE_AGENT_RUNTIME_REQUIRE(
        simulator.inventoryQuantity("SKU-1", "LOCATION-A") == 5
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        simulator.locationOccupancy("LOCATION-A") == 5
    );

    // Successful receipt.
    ReceiveStockAction receive(
        "SKU-1",
        "LOCATION-A",
        3
    );

    const auto successful_result = simulator.executeAction(receive);

    RELIABLE_AGENT_RUNTIME_REQUIRE(successful_result.status() == WarehouseSimulationStatus::SUCCEEDED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(successful_result.effectDisposition() == ExecutionEffectDisposition::EFFECT_CONFIRMED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.inventoryQuantity("SKU-1", "LOCATION-A") == 8);

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.locationOccupancy("LOCATION-A") == 8);

    // Receipt exceeding remaining capacity.
    ReceiveStockAction excessive_receive(
        "SKU-1",
        "LOCATION-A",
        3
    );

    const auto rejected_result = simulator.executeAction(excessive_receive);

    RELIABLE_AGENT_RUNTIME_REQUIRE(rejected_result.status() == WarehouseSimulationStatus::CAPACITY_EXCEEDED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(rejected_result.effectDisposition() == ExecutionEffectDisposition::NO_EFFECT_CONFIRMED);

    // Rejected operation must not mutate warehouse state.
    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.inventoryQuantity("SKU-1", "LOCATION-A") == 8);

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.locationOccupancy("LOCATION-A") == 8);
}
