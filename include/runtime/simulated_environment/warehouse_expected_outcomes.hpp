#pragma once

#include "runtime/simulated_environment/warehouse_expected_outcome.hpp"

#include <cstdint>
#include <string>
#include <utility>

namespace runtime::warehouse
{

class InventoryQuantityExpectedOutcome final
    : public WarehouseExpectedOutcome
{
public:
    InventoryQuantityExpectedOutcome(std::string sku_id, std::string location_id, std::uint64_t expected_quantity)
        : sku_id_(std::move(sku_id)), location_id_(std::move(location_id)), expected_quantity_(expected_quantity)
    {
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
    std::uint64_t expectedQuantity() const noexcept
    {
        return expected_quantity_;
    }

private:
    const std::string sku_id_;
    const std::string location_id_;
    const std::uint64_t expected_quantity_;
};


class TransferExpectedOutcome final
    : public WarehouseExpectedOutcome
{
public:
    TransferExpectedOutcome( std::string sku_id, std::string source_location_id, std::uint64_t expected_source_quantity, std::string destination_location_id,
          std::uint64_t expected_destination_quantity)
        : sku_id_(std::move(sku_id)), source_location_id_(std::move(source_location_id)), expected_source_quantity_(expected_source_quantity),
          destination_location_id_(std::move(destination_location_id)),
          expected_destination_quantity_(expected_destination_quantity)
    {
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
    std::uint64_t expectedSourceQuantity() const noexcept
    {
        return expected_source_quantity_;
    }

    [[nodiscard]]
    const std::string& destinationLocationId() const noexcept
    {
        return destination_location_id_;
    }

    [[nodiscard]]
    std::uint64_t expectedDestinationQuantity() const noexcept
    {
        return expected_destination_quantity_;
    }

private:
    const std::string sku_id_;
    const std::string source_location_id_;
    const std::uint64_t expected_source_quantity_;
    const std::string destination_location_id_;
    const std::uint64_t expected_destination_quantity_;
};

} // namespace runtime::warehouse
