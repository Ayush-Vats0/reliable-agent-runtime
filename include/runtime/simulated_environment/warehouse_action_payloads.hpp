#pragma once

#include "runtime/simulated_environment/warehouse_action_payload.hpp"

#include <cstdint>
#include <string>
#include <utility>

namespace runtime::warehouse
{

class InspectInventoryAction final : public WarehouseActionPayload
{
public:
    InspectInventoryAction(std::string sku_id, std::string location_id) : sku_id_(std::move(sku_id)), location_id_(std::move(location_id))
    {
    }

    [[nodiscard]]
    WarehouseActionType actionType() const noexcept override
    {
        return WarehouseActionType::INSPECT_INVENTORY;
    }

    [[nodiscard]]
    const std::string& skuId() const noexcept
    {
        return sku_id_;
    }

    [[nodiscard]]
    const std::string& locationId() const noexcept
    {
        return location_id_;
    }

private:
    const std::string sku_id_;
    const std::string location_id_;
};


class ReceiveStockAction final : public WarehouseActionPayload
{
public:
    ReceiveStockAction(std::string sku_id, std::string location_id, std::uint64_t quantity)
      : sku_id_(std::move(sku_id)), location_id_(std::move(location_id)), quantity_(quantity)
    {
    }

    [[nodiscard]]
    WarehouseActionType actionType() const noexcept override
    {
        return WarehouseActionType::RECEIVE_STOCK;
    }

    [[nodiscard]]
    const std::string& skuId() const noexcept
    {
        return sku_id_;
    }

    [[nodiscard]]
    const std::string& locationId() const noexcept
    {
        return location_id_;
    }

    [[nodiscard]]
    std::uint64_t quantity() const noexcept
    {
        return quantity_;
    }

private:
    const std::string sku_id_;
    const std::string location_id_;
    const std::uint64_t quantity_;
};


class PickStockAction final : public WarehouseActionPayload
{
public:
    PickStockAction(std::string sku_id, std::string location_id, std::uint64_t quantity)
        : sku_id_(std::move(sku_id)), location_id_(std::move(location_id)), quantity_(quantity)
    {
    }

    [[nodiscard]]
    WarehouseActionType actionType() const noexcept override
    {
        return WarehouseActionType::PICK_STOCK;
    }

    [[nodiscard]]
    const std::string& skuId() const noexcept
    {
        return sku_id_;
    }

    [[nodiscard]]
    const std::string& locationId() const noexcept
    {
        return location_id_;
    }

    [[nodiscard]]
    std::uint64_t quantity() const noexcept
    {
        return quantity_;
    }

private:
    const std::string sku_id_;
    const std::string location_id_;
    const std::uint64_t quantity_;
};


class TransferStockAction final : public WarehouseActionPayload
{
public:
    TransferStockAction(std::string sku_id, std::string source_location_id, std::string destination_location_id, std::uint64_t quantity)
        : sku_id_(std::move(sku_id)), source_location_id_(std::move(source_location_id)), destination_location_id_(std::move(destination_location_id)),
          quantity_(quantity)
    {
    }

    [[nodiscard]]
    WarehouseActionType actionType() const noexcept override
    {
        return WarehouseActionType::TRANSFER_STOCK;
    }

    [[nodiscard]]
    const std::string& skuId() const noexcept
    {
        return sku_id_;
    }

    [[nodiscard]]
    const std::string& sourceLocationId() const noexcept
    {
        return source_location_id_;
    }

    [[nodiscard]]
    const std::string& destinationLocationId() const noexcept
    {
        return destination_location_id_;
    }

    [[nodiscard]]
    std::uint64_t quantity() const noexcept
    {
        return quantity_;
    }

private:
    const std::string sku_id_;
    const std::string source_location_id_;
    const std::string destination_location_id_;
    const std::uint64_t quantity_;
};

} // namespace runtime::warehouse
