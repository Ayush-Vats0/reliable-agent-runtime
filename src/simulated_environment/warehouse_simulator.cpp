#include "runtime/simulated_environment/warehouse_simulator.hpp"

#include <algorithm>
#include <cctype>
#include <limits>
#include <stdexcept>
#include <utility>

namespace runtime::warehouse
{
namespace
{

bool isValidIdentifier(const std::string& value)
{
    if (value.empty())
    {
        return false;
    }

    return std::none_of(value.begin(), value.end(), [](unsigned char character)
        {
            return std::isspace(character) != 0;
        });
}

} // namespace

WarehouseSimulator::WarehouseSimulator(
    std::vector<std::string> registered_sku_ids, std::vector<WarehouseLocationDefinition> locations, std::vector<WarehouseInventoryEntry> initial_inventory)
{
    for (std::string& sku_id : registered_sku_ids)
    {
        if (!isValidIdentifier(sku_id))
        {
            throw std::invalid_argument("WarehouseSimulator: invalid SKU identifier");
        }

        const auto [iterator, inserted] = registered_sku_ids_.insert(std::move(sku_id));

        (void)iterator;

        if (!inserted)
        {
            throw std::invalid_argument("WarehouseSimulator: duplicate SKU identifier");
        }
    }

    for (WarehouseLocationDefinition& location : locations)
    {
        if (!isValidIdentifier(location.location_id))
        {
            throw std::invalid_argument("WarehouseSimulator: invalid location identifier");
        }

        const auto [iterator, inserted] = location_capacities_.emplace(std::move(location.location_id), location.capacity);

        (void)iterator;

        if (!inserted)
        {
            throw std::invalid_argument("WarehouseSimulator: duplicate location identifier");
        }

        location_occupancy_.emplace(iterator->first, Quantity{0});
    }

    for (const WarehouseInventoryEntry& entry : initial_inventory)
    {
        if (registered_sku_ids_.find(entry.sku_id) == registered_sku_ids_.end())
        {
            throw std::invalid_argument("WarehouseSimulator: inventory references unknown SKU");
        }

        if (location_capacities_.find(entry.location_id) == location_capacities_.end())
        {
            throw std::invalid_argument("WarehouseSimulator: inventory references unknown location");
        }

        auto& sku_inventory = inventory_by_sku_[entry.sku_id];

        const auto [inventory_iterator, inserted] = sku_inventory.emplace(entry.location_id, entry.quantity);

        (void)inventory_iterator;

        if (!inserted)
        {
            throw std::invalid_argument("WarehouseSimulator: duplicate SKU-location inventory entry");
        }

        Quantity& occupancy = location_occupancy_.at(entry.location_id);

        if (entry.quantity > std::numeric_limits<Quantity>::max() - occupancy)
        {
            throw std::overflow_error("WarehouseSimulator: location occupancy overflow");
        }

        occupancy += entry.quantity;
    }

    for (const auto& [location_id, capacity] : location_capacities_)
    {
        const Quantity occupancy = location_occupancy_.at(location_id);

        if (occupancy > capacity)
        {
            throw std::invalid_argument("WarehouseSimulator: initial inventory exceeds location capacity");
        }
    }
}

bool WarehouseSimulator::hasSku(const std::string& sku_id) const
{
    return registered_sku_ids_.find(sku_id) != registered_sku_ids_.end();
}

bool WarehouseSimulator::hasLocation(const std::string& location_id) const
{
    return location_capacities_.find(location_id) != location_capacities_.end();
}

std::optional<WarehouseSimulator::Quantity> WarehouseSimulator::inventoryQuantity(const std::string& sku_id, const std::string& location_id) const
{
    if (!hasSku(sku_id) || !hasLocation(location_id))
    {
        return std::nullopt;
    }

    const auto sku_iterator = inventory_by_sku_.find(sku_id);

    if (sku_iterator == inventory_by_sku_.end())
    {
        return Quantity{0};
    }

    const auto location_iterator = sku_iterator->second.find(location_id);

    if (location_iterator == sku_iterator->second.end())
    {
        return Quantity{0};
    }

    return location_iterator->second;
}

std::optional<WarehouseSimulator::Quantity> WarehouseSimulator::locationOccupancy(const std::string& location_id) const
{
    const auto iterator = location_occupancy_.find(location_id);

    if (iterator == location_occupancy_.end())
    {
        return std::nullopt;
    }

    return iterator->second;
}

std::optional<WarehouseSimulator::Quantity> WarehouseSimulator::locationCapacity(const std::string& location_id) const
{
    const auto iterator = location_capacities_.find(location_id);

    if (iterator == location_capacities_.end())
    {
        return std::nullopt;
    }

    return iterator->second;
}

} // namespace runtime::warehouse
