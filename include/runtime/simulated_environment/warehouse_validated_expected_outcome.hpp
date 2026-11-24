#pragma once

#include <memory>

#include "runtime/common/validated_expected_outcome.hpp"
#include "runtime/simulated_environment/warehouse_expected_outcome.hpp"

namespace runtime::warehouse
{

class WarehouseEnvironmentValidator;

class WarehouseValidatedExpectedOutcome final
    : public runtime::common::ValidatedExpectedOutcome
{
public:
    WarehouseValidatedExpectedOutcome(const WarehouseValidatedExpectedOutcome&) = default;

    WarehouseValidatedExpectedOutcome(WarehouseValidatedExpectedOutcome&&) = default;

    WarehouseValidatedExpectedOutcome& operator=(const WarehouseValidatedExpectedOutcome&) = delete;

    WarehouseValidatedExpectedOutcome& operator=(WarehouseValidatedExpectedOutcome&&) = delete;

    [[nodiscard]]
    const std::shared_ptr<const WarehouseExpectedOutcome>& warehouseExpectedOutcome() const noexcept
    {
        return warehouse_expected_outcome_;
    }

private:
    explicit WarehouseValidatedExpectedOutcome(std::shared_ptr<const WarehouseExpectedOutcome> warehouse_expected_outcome)
        : warehouse_expected_outcome_(std::move(warehouse_expected_outcome))
    {
    }

    friend class WarehouseEnvironmentValidator;

    const std::shared_ptr<const WarehouseExpectedOutcome> warehouse_expected_outcome_;
};

} // namespace runtime::warehouse

