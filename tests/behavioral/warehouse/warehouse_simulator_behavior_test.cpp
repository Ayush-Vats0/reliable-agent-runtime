#include "test_runner.hpp"

#include "runtime/simulated_environment/warehouse_simulator.hpp"
#include "runtime/simulated_environment/warehouse_action_payloads.hpp"
#include "runtime/simulated_environment/warehouse_simulation_result.hpp"
#include "runtime/execution/execution_effect_disposition.hpp"
#include "runtime/simulated_environment/warehouse_execution_evidence.hpp"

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

RELIABLE_AGENT_RUNTIME_TEST_CASE(
    warehouse_supports_all_four_approved_actions)
{
    using namespace runtime::warehouse;
    using runtime::execution::ExecutionEffectDisposition;

    WarehouseSimulator simulator(
        {"SKU-1"},
        {
            {"LOCATION-A", 10},
            {"LOCATION-B", 10}
        },
        {
            {"SKU-1", "LOCATION-A", 5},
            {"SKU-1", "LOCATION-B", 2}
        }
    );

    // 1. INSPECT_INVENTORY
    InspectInventoryAction inspect(
        "SKU-1",
        "LOCATION-A"
    );

    const auto inspect_result = simulator.executeAction(inspect);

    RELIABLE_AGENT_RUNTIME_REQUIRE(inspect_result.status() == WarehouseSimulationStatus::SUCCEEDED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        inspect_result.effectDisposition() ==
        ExecutionEffectDisposition::NO_EFFECT_CONFIRMED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(inspect_result.evidence() != nullptr);

    const auto* inventory_evidence =
        dynamic_cast<const WarehouseInventoryEvidence*>(
            inspect_result.evidence().get()
        );

    RELIABLE_AGENT_RUNTIME_REQUIRE(inventory_evidence != nullptr);

    RELIABLE_AGENT_RUNTIME_REQUIRE(inventory_evidence->observedQuantity() == 5);

    // 2. RECEIVE_STOCK
    ReceiveStockAction receive(
        "SKU-1",
        "LOCATION-A",
        2
    );

    const auto receive_result = simulator.executeAction(receive);

    RELIABLE_AGENT_RUNTIME_REQUIRE(receive_result.status() == WarehouseSimulationStatus::SUCCEEDED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        receive_result.effectDisposition() ==
        ExecutionEffectDisposition::EFFECT_CONFIRMED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.inventoryQuantity("SKU-1", "LOCATION-A") == 7);

    // 3. PICK_STOCK
    PickStockAction pick(
        "SKU-1",
        "LOCATION-A",
        3
    );

    const auto pick_result = simulator.executeAction(pick);

    RELIABLE_AGENT_RUNTIME_REQUIRE(pick_result.status() == WarehouseSimulationStatus::SUCCEEDED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        pick_result.effectDisposition() ==
        ExecutionEffectDisposition::EFFECT_CONFIRMED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.inventoryQuantity("SKU-1", "LOCATION-A") == 4);

    // 4. TRANSFER_STOCK
    TransferStockAction transfer(
        "SKU-1",
        "LOCATION-A",
        "LOCATION-B",
        2
    );

    const auto transfer_result = simulator.executeAction(transfer);

    RELIABLE_AGENT_RUNTIME_REQUIRE(transfer_result.status() == WarehouseSimulationStatus::SUCCEEDED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        transfer_result.effectDisposition() ==
        ExecutionEffectDisposition::EFFECT_CONFIRMED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.inventoryQuantity("SKU-1", "LOCATION-A") == 2);

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.inventoryQuantity("SKU-1", "LOCATION-B") == 4);

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.locationOccupancy("LOCATION-A") == 2);

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.locationOccupancy("LOCATION-B") == 4);
}

RELIABLE_AGENT_RUNTIME_TEST_CASE(warehouse_stock_transfer_is_atomic)
{
    using namespace runtime::warehouse;
    using runtime::execution::ExecutionEffectDisposition;

    WarehouseSimulator simulator(
        {"SKU-1"},
        {
            {"LOCATION-A", 10},
            {"LOCATION-B", 5}
        },
        {
            {"SKU-1", "LOCATION-A", 4},
            {"SKU-1", "LOCATION-B", 4}
        }
    );

    // Rejected: insufficient source stock.
    TransferStockAction insufficient_stock_transfer(
        "SKU-1",
        "LOCATION-A",
        "LOCATION-B",
        5
    );

    const auto insufficient_result = simulator.executeAction(insufficient_stock_transfer);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        insufficient_result.status() ==
        WarehouseSimulationStatus::INSUFFICIENT_STOCK
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        insufficient_result.effectDisposition() ==
        ExecutionEffectDisposition::NO_EFFECT_CONFIRMED
    );

    // Neither location may have changed.
    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.inventoryQuantity("SKU-1", "LOCATION-A") == 4);

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.inventoryQuantity("SKU-1", "LOCATION-B") == 4);

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.locationOccupancy("LOCATION-A") == 4);

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.locationOccupancy("LOCATION-B") == 4);

    // Rejected: destination has insufficient remaining capacity.
    TransferStockAction capacity_exceeded_transfer(
        "SKU-1",
        "LOCATION-A",
        "LOCATION-B",
        2
    );

    const auto capacity_result =
        simulator.executeAction(capacity_exceeded_transfer);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        capacity_result.status() ==
        WarehouseSimulationStatus::CAPACITY_EXCEEDED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        capacity_result.effectDisposition() ==
        ExecutionEffectDisposition::NO_EFFECT_CONFIRMED
    );

    // Again, neither side may have changed.
    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.inventoryQuantity("SKU-1", "LOCATION-A") == 4);

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.inventoryQuantity("SKU-1", "LOCATION-B") == 4);

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.locationOccupancy("LOCATION-A") == 4);

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.locationOccupancy("LOCATION-B") == 4);
}

RELIABLE_AGENT_RUNTIME_TEST_CASE(warehouse_enforces_aggregate_capacity_across_multiple_skus)
{
    using namespace runtime::warehouse;
    using runtime::execution::ExecutionEffectDisposition;

    WarehouseSimulator simulator(
        {"SKU-1", "SKU-2"},
        {
            {"LOCATION-A", 10}
        },
        {
            {"SKU-1", "LOCATION-A", 6},
            {"SKU-2", "LOCATION-A", 3}
        }
    );

    // Initial occupancy is the sum of both registered SKUs.
    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.inventoryQuantity("SKU-1", "LOCATION-A") == 6);

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.inventoryQuantity("SKU-2", "LOCATION-A") == 3);

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.locationOccupancy("LOCATION-A") == 9);

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.locationCapacity("LOCATION-A") == 10);

    // One additional unit reaches the aggregate capacity exactly.
    ReceiveStockAction accepted_receive(
        "SKU-2",
        "LOCATION-A",
        1
    );

    const auto accepted_result = simulator.executeAction(accepted_receive);

    RELIABLE_AGENT_RUNTIME_REQUIRE(accepted_result.status() == WarehouseSimulationStatus::SUCCEEDED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        accepted_result.effectDisposition() ==
        ExecutionEffectDisposition::EFFECT_CONFIRMED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.inventoryQuantity("SKU-1", "LOCATION-A") == 6);

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.inventoryQuantity("SKU-2", "LOCATION-A") == 4);

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.locationOccupancy("LOCATION-A") == 10);

    // SKU-2 would still be below the location capacity individually,
    // but the combined occupancy would exceed it.
    ReceiveStockAction rejected_receive(
        "SKU-2",
        "LOCATION-A",
        1
    );

    const auto rejected_result = simulator.executeAction(rejected_receive);

    RELIABLE_AGENT_RUNTIME_REQUIRE(rejected_result.status() == WarehouseSimulationStatus::CAPACITY_EXCEEDED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        rejected_result.effectDisposition() ==
        ExecutionEffectDisposition::NO_EFFECT_CONFIRMED
    );

    // Rejection must leave every SKU and aggregate occupancy unchanged.
    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.inventoryQuantity("SKU-1", "LOCATION-A") == 6);

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.inventoryQuantity("SKU-2", "LOCATION-A") == 4);

    RELIABLE_AGENT_RUNTIME_REQUIRE(simulator.locationOccupancy("LOCATION-A") == 10);
}
