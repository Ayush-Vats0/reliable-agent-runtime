#pragma once

#include <memory>
#include <utility>

#include "runtime/execution/execution_evidence.hpp"

namespace runtime::warehouse
{

enum class WarehouseSimulationStatus
{
    SUCCEEDED,
    INVALID_ACTION,
    SKU_NOT_REGISTERED,
    LOCATION_NOT_REGISTERED,
    INSUFFICIENT_STOCK,
    CAPACITY_EXCEEDED,
    STATE_INCONSISTENT
};

class WarehouseSimulationResult final
{
public:
    explicit WarehouseSimulationResult(WarehouseSimulationStatus status, std::shared_ptr<const runtime::execution::ExecutionEvidence> evidence = {}) noexcept
        : status_(status), evidence_(std::move(evidence))
    {
    }

    WarehouseSimulationResult(const WarehouseSimulationResult&) = default;

    WarehouseSimulationResult(WarehouseSimulationResult&&) noexcept = default;

    WarehouseSimulationResult& operator=(const WarehouseSimulationResult&) = delete;

    WarehouseSimulationResult& operator=(WarehouseSimulationResult&&) = delete;

    [[nodiscard]]
    WarehouseSimulationStatus status() const noexcept
    {
        return status_;
    }

    [[nodiscard]]
    const std::shared_ptr<const runtime::execution::ExecutionEvidence>& evidence() const noexcept
    {
        return evidence_;
    }

private:
    const WarehouseSimulationStatus status_;
    const std::shared_ptr<const runtime::execution::ExecutionEvidence> evidence_;
};

} // namespace runtime::warehouse
