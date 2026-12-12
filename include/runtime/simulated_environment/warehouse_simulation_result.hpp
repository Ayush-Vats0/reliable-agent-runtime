#pragma once

#include <memory>
#include <utility>

#include "runtime/execution/execution_effect_disposition.hpp"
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
    explicit WarehouseSimulationResult(
        WarehouseSimulationStatus status,
        std::shared_ptr<const runtime::execution::ExecutionEvidence> evidence = {},
        runtime::execution::ExecutionEffectDisposition effect_disposition =
            runtime::execution::ExecutionEffectDisposition::EFFECT_UNKNOWN) noexcept
        : status_(status),
          evidence_(std::move(evidence)),
          effect_disposition_(effect_disposition)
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

    [[nodiscard]]
    runtime::execution::ExecutionEffectDisposition effectDisposition() const noexcept
    {
        return effect_disposition_;
    }

private:
    const WarehouseSimulationStatus status_;
    const std::shared_ptr<const runtime::execution::ExecutionEvidence> evidence_;
    const runtime::execution::ExecutionEffectDisposition effect_disposition_;
};

} // namespace runtime::warehouse
