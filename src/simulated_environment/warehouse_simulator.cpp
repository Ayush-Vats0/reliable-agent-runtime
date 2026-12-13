#include "runtime/simulated_environment/warehouse_simulator.hpp"
#include "runtime/simulated_environment/warehouse_action_payloads.hpp"
#include "runtime/simulated_environment/warehouse_execution_evidence.hpp"
#include <memory>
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

runtime::execution::ExecutorHealthStatus WarehouseSimulator::executorHealthStatus() const noexcept
{
    return executor_health_status_;
}

void WarehouseSimulator::setExecutorHealthStatus(runtime::execution::ExecutorHealthStatus status) noexcept
{
    executor_health_status_ = status;
}

WarehouseSimulationResult WarehouseSimulator::executeAction(const WarehouseActionPayload& action)
{

    using runtime::execution::ExecutionEffectDisposition;

    constexpr auto NO_EFFECT = ExecutionEffectDisposition::NO_EFFECT_CONFIRMED;

    constexpr auto EFFECT_OCCURRED = ExecutionEffectDisposition::EFFECT_CONFIRMED;

    constexpr auto EFFECT_UNKNOWN = ExecutionEffectDisposition::EFFECT_UNKNOWN;

    switch (action.actionType())
    {
        case WarehouseActionType::INSPECT_INVENTORY:
        {
            const auto* inspect = dynamic_cast<const InspectInventoryAction*>(&action);

            if (inspect == nullptr)
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::INVALID_ACTION, {}, NO_EFFECT};
            }

            if (!hasSku(inspect->skuId()))
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::SKU_NOT_REGISTERED, {}, NO_EFFECT};
            }

            if (!hasLocation(inspect->locationId()))
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::LOCATION_NOT_REGISTERED, {}, NO_EFFECT};
            }

            const auto quantity = inventoryQuantity(inspect->skuId(), inspect->locationId());

            const auto occupancy = locationOccupancy(inspect->locationId());

            const auto capacity = locationCapacity(inspect->locationId());

            if (!quantity.has_value() || !occupancy.has_value() || !capacity.has_value() || *occupancy > *capacity)
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::STATE_INCONSISTENT, {}, EFFECT_UNKNOWN};
            }

            auto evidence = std::make_shared<const WarehouseInventoryEvidence>(inspect->skuId(), inspect->locationId(), *quantity);

            return WarehouseSimulationResult{WarehouseSimulationStatus::SUCCEEDED, std::move(evidence), NO_EFFECT};
        }

        case WarehouseActionType::RECEIVE_STOCK:
        {
            const auto* receive = dynamic_cast<const ReceiveStockAction*>(&action);

            if (receive == nullptr)
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::INVALID_ACTION, {}, NO_EFFECT};
            }

            if (receive->quantity() == 0)
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::INVALID_ACTION, {}, NO_EFFECT};
            }

            if (!hasSku(receive->skuId()))
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::SKU_NOT_REGISTERED, {}, NO_EFFECT};
            }

            if (!hasLocation(receive->locationId()))
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::LOCATION_NOT_REGISTERED, {}, NO_EFFECT};
            }

            const auto occupancy = locationOccupancy(receive->locationId());

            const auto capacity = locationCapacity(receive->locationId());

            const auto current_quantity = inventoryQuantity(receive->skuId(), receive->locationId());

            if (!occupancy.has_value() || !capacity.has_value() || !current_quantity.has_value() || *occupancy > *capacity)
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::STATE_INCONSISTENT, {}, EFFECT_UNKNOWN};
            }

            if (receive->quantity() > *capacity - *occupancy)
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::CAPACITY_EXCEEDED, {}, NO_EFFECT};
            }

            if (receive->quantity() > std::numeric_limits<Quantity>::max() - *current_quantity)
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::STATE_INCONSISTENT, {}, EFFECT_UNKNOWN};
            }

            const Quantity resulting_quantity = *current_quantity + receive->quantity();

            auto evidence = std::make_shared<const WarehouseInventoryEvidence>(receive->skuId(), receive->locationId(), resulting_quantity);

            auto& sku_inventory = inventory_by_sku_[receive->skuId()];

            auto [inventory_iterator, inserted] = sku_inventory.try_emplace(receive->locationId(), Quantity{0});

            (void)inserted;

            inventory_iterator->second += receive->quantity();

            location_occupancy_.at(receive->locationId()) += receive->quantity();

            return WarehouseSimulationResult{WarehouseSimulationStatus::SUCCEEDED, std::move(evidence), EFFECT_OCCURRED};
        }

        case WarehouseActionType::PICK_STOCK:
        {
            const auto* pick = dynamic_cast<const PickStockAction*>(&action);

            if (pick == nullptr)
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::INVALID_ACTION, {}, NO_EFFECT};
            }

            if (pick->quantity() == 0)
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::INVALID_ACTION, {}, NO_EFFECT};
            }

            if (!hasSku(pick->skuId()))
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::SKU_NOT_REGISTERED, {}, NO_EFFECT};
            }

            if (!hasLocation(pick->locationId()))
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::LOCATION_NOT_REGISTERED, {}, NO_EFFECT};
            }

            const auto current_quantity = inventoryQuantity(pick->skuId(), pick->locationId());

            const auto occupancy = locationOccupancy(pick->locationId());

            const auto capacity = locationCapacity(pick->locationId());

            if (!current_quantity.has_value() || !occupancy.has_value() || !capacity.has_value() || *occupancy > *capacity)
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::STATE_INCONSISTENT, {}, EFFECT_UNKNOWN};
            }

            if (*current_quantity < pick->quantity())
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::INSUFFICIENT_STOCK, {}, NO_EFFECT};
            }

            if (*occupancy < pick->quantity())
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::STATE_INCONSISTENT, {}, EFFECT_UNKNOWN};
            }

            const Quantity resulting_quantity = *current_quantity - pick->quantity();

            auto evidence = std::make_shared<const WarehouseInventoryEvidence>(pick->skuId(), pick->locationId(), resulting_quantity);

            auto& sku_inventory = inventory_by_sku_.at(pick->skuId());

            auto& inventory_quantity = sku_inventory.at(pick->locationId());

            inventory_quantity -= pick->quantity();

            location_occupancy_.at(pick->locationId()) -= pick->quantity();

            return WarehouseSimulationResult{ WarehouseSimulationStatus::SUCCEEDED, std::move(evidence), EFFECT_OCCURRED};
        }

        case WarehouseActionType::TRANSFER_STOCK:
        {
            const auto* transfer = dynamic_cast<const TransferStockAction*>(&action);

            if (transfer == nullptr)
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::INVALID_ACTION, {}, NO_EFFECT};
            }

            if (transfer->quantity() == 0 || transfer->sourceLocationId() == transfer->destinationLocationId())
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::INVALID_ACTION, {}, NO_EFFECT};
            }

            if (!hasSku(transfer->skuId()))
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::SKU_NOT_REGISTERED, {}, NO_EFFECT};
            }

            if (!hasLocation(transfer->sourceLocationId()) || !hasLocation(transfer->destinationLocationId()))
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::LOCATION_NOT_REGISTERED, {}, NO_EFFECT};
            }

            const auto source_quantity = inventoryQuantity(transfer->skuId(), transfer->sourceLocationId());

            const auto source_occupancy = locationOccupancy(transfer->sourceLocationId());

            const auto destination_occupancy = locationOccupancy(transfer->destinationLocationId());

            const auto destination_capacity = locationCapacity(transfer->destinationLocationId());

            const auto destination_quantity = inventoryQuantity(transfer->skuId(), transfer->destinationLocationId());

            const auto source_capacity = locationCapacity(transfer->sourceLocationId());

            if (!source_quantity.has_value() || !source_occupancy.has_value() || !destination_occupancy.has_value() || !destination_capacity.has_value()
                || !destination_quantity.has_value() || !source_capacity.has_value() || *source_occupancy > *source_capacity
                || *destination_occupancy > *destination_capacity)
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::STATE_INCONSISTENT, {}, EFFECT_UNKNOWN};
            }

            if (*source_quantity < transfer->quantity())
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::INSUFFICIENT_STOCK, {}, NO_EFFECT};
            }

            if (*source_occupancy < transfer->quantity())
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::STATE_INCONSISTENT, {}, EFFECT_UNKNOWN};
            }

            if (transfer->quantity() > *destination_capacity - *destination_occupancy)
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::CAPACITY_EXCEEDED, {}, NO_EFFECT};
            }

            if (transfer->quantity() > std::numeric_limits<Quantity>::max() - *destination_quantity)
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::STATE_INCONSISTENT, {}, EFFECT_UNKNOWN};
            }

            if (transfer->quantity() > std::numeric_limits<Quantity>::max() - *destination_occupancy)
            {
                return WarehouseSimulationResult{WarehouseSimulationStatus::STATE_INCONSISTENT, {}, EFFECT_UNKNOWN};
            }

            const Quantity resulting_source_quantity = *source_quantity - transfer->quantity();

            const Quantity resulting_destination_quantity = *destination_quantity + transfer->quantity();

            auto evidence = std::make_shared<const WarehouseTransferEvidence>(transfer->skuId(), transfer->sourceLocationId(), transfer->destinationLocationId(),
                            resulting_source_quantity, resulting_destination_quantity);

            auto& sku_inventory = inventory_by_sku_.at(transfer->skuId());

            auto& source_inventory = sku_inventory.at(transfer->sourceLocationId());

            // Prepare the destination entry before changing either
            // inventory quantity or location occupancy.
           auto [destination_iterator, inserted] = sku_inventory.try_emplace(transfer->destinationLocationId(), Quantity{0});

           (void)inserted;

           // Commit: all domain checks have passed.
           source_inventory -= transfer->quantity();

           destination_iterator->second += transfer->quantity();

           location_occupancy_.at(transfer->sourceLocationId()) -= transfer->quantity();

           location_occupancy_.at(transfer->destinationLocationId()) += transfer->quantity();

           return WarehouseSimulationResult{WarehouseSimulationStatus::SUCCEEDED, std::move(evidence), EFFECT_OCCURRED};
        }
    }

    return WarehouseSimulationResult{WarehouseSimulationStatus::INVALID_ACTION, {}, NO_EFFECT};
}

} // namespace runtime::warehouse
