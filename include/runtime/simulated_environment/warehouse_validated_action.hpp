#pragma once

#include <memory>

#include "runtime/common/validated_action.hpp"
#include "runtime/simulated_environment/warehouse_action_payload.hpp"

namespace runtime::warehouse
{

class WarehouseEnvironmentValidator;

class WarehouseValidatedAction final
    : public runtime::common::ValidatedAction
{
public:
    WarehouseValidatedAction(const WarehouseValidatedAction&) = default;
    WarehouseValidatedAction(WarehouseValidatedAction&&) = default;

    WarehouseValidatedAction& operator=(const WarehouseValidatedAction&) = delete;

    WarehouseValidatedAction& operator=(WarehouseValidatedAction&&) = delete;

    [[nodiscard]]
    const std::shared_ptr<const WarehouseActionPayload>& warehousePayload() const noexcept
    {
        return warehouse_payload_;
    }

private:
    explicit WarehouseValidatedAction(std::shared_ptr<const WarehouseActionPayload> warehouse_payload)
        : warehouse_payload_(std::move(warehouse_payload))
    {
    }

    friend class WarehouseEnvironmentValidator;

    const std::shared_ptr<const WarehouseActionPayload> warehouse_payload_;
};

} // namespace runtime::warehouse
