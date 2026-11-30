#pragma once

#include <cstdint>
#include <string>
#include <utility>

#include "runtime/execution/execution_evidence.hpp"

namespace runtime::warehouse
{

class WarehouseInventoryEvidence final
    : public runtime::execution::ExecutionEvidence
{
public:
    WarehouseInventoryEvidence(std::string sku_id, std::string location_id, std::uint64_t observed_quantity)
        : sku_id_(std::move(sku_id)), location_id_(std::move(location_id)), observed_quantity_(observed_quantity)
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
    std::uint64_t observedQuantity() const noexcept
    {
        return observed_quantity_;
    }

private:
    const std::string sku_id_;
    const std::string location_id_;
    const std::uint64_t observed_quantity_;
};


class WarehouseTransferEvidence final
    : public runtime::execution::ExecutionEvidence
{
public:
    WarehouseTransferEvidence(std::string sku_id, std::string source_location_id, std::string destination_location_id, std::uint64_t observed_source_quantity,
        std::uint64_t observed_destination_quantity)
        : sku_id_(std::move(sku_id)), source_location_id_(std::move(source_location_id)), destination_location_id_(std::move(destination_location_id)),
          observed_source_quantity_(observed_source_quantity), observed_destination_quantity_(observed_destination_quantity)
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
    const std::string& destinationLocationId() const noexcept
    {
        return destination_location_id_;
    }

    [[nodiscard]]
    std::uint64_t observedSourceQuantity() const noexcept
    {
        return observed_source_quantity_;
    }

    [[nodiscard]]
    std::uint64_t observedDestinationQuantity() const noexcept
    {
        return observed_destination_quantity_;
    }

private:
    const std::string sku_id_;
    const std::string source_location_id_;
    const std::string destination_location_id_;
    const std::uint64_t observed_source_quantity_;
    const std::uint64_t observed_destination_quantity_;
};

} // namespace runtime::warehouse
