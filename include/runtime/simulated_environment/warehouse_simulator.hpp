#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "runtime/simulated_environment/warehouse_simulation_result.hpp"
#include "runtime/execution/executor_health_status.hpp"

namespace runtime::warehouse
{

struct WarehouseLocationDefinition final
{
    std::string location_id;
    std::uint64_t capacity;
};

struct WarehouseInventoryEntry final
{
    std::string sku_id;
    std::string location_id;
    std::uint64_t quantity;
};

class WarehouseActionPayload;

class WarehouseSimulator final
{
public:
    using Quantity = std::uint64_t;

    WarehouseSimulator(
        std::vector<std::string> registered_sku_ids, std::vector<WarehouseLocationDefinition> locations, std::vector<WarehouseInventoryEntry> initial_inventory);

    [[nodiscard]]
    bool hasSku(const std::string& sku_id) const;

    [[nodiscard]]
    bool hasLocation(const std::string& location_id) const;

    [[nodiscard]]
    std::optional<Quantity> inventoryQuantity(const std::string& sku_id, const std::string& location_id) const;

    [[nodiscard]]
    std::optional<Quantity> locationOccupancy(const std::string& location_id) const;

    [[nodiscard]]
    std::optional<Quantity> locationCapacity(const std::string& location_id) const;

    [[nodiscard]]
    WarehouseSimulationResult executeAction(const WarehouseActionPayload& action);

    [[nodiscard]]
    runtime::execution::ExecutorHealthStatus executorHealthStatus() const noexcept;

    void setExecutorHealthStatus(runtime::execution::ExecutorHealthStatus status) noexcept;

private:
    std::unordered_set<std::string> registered_sku_ids_;

    std::unordered_map<std::string, Quantity> location_capacities_;

    std::unordered_map<std::string, std::unordered_map<std::string, Quantity>> inventory_by_sku_;

    std::unordered_map<std::string, Quantity> location_occupancy_;

    runtime::execution::ExecutorHealthStatus executor_health_status_{runtime::execution::ExecutorHealthStatus::HEALTHY};
};

} // namespace runtime::warehouse
