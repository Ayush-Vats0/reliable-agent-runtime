#pragma once

#include <memory>
#include <optional>
#include <vector>
#include <string>

#include "runtime/execution/environment_execution_port.hpp"
#include "runtime/execution/execution_evidence.hpp"
#include "runtime/simulated_environment/warehouse_simulator.hpp"
#include "runtime/execution/execution_effect_disposition.hpp"

namespace runtime::warehouse
{

class WarehouseExecutionPort final
    : public runtime::execution::EnvironmentExecutionPort
{
public:
    explicit WarehouseExecutionPort(WarehouseSimulator& simulator) noexcept;

    WarehouseExecutionPort(const WarehouseExecutionPort&) = delete;
    WarehouseExecutionPort(WarehouseExecutionPort&&) = delete;

    WarehouseExecutionPort& operator=(const WarehouseExecutionPort&) = delete;
    WarehouseExecutionPort& operator=(WarehouseExecutionPort&&) = delete;

    [[nodiscard]]
    runtime::execution::ExecutionResult execute(const runtime::execution::ExecutionRequest& request) override;

    [[nodiscard]]
    std::optional<runtime::execution::ExecutionResult> queryResult(const runtime::OperationId& operation_id, const runtime::AttemptId& attempt_id) const override;

    [[nodiscard]]
    runtime::execution::ExecutorHealthStatus queryExecutorHealthStatus() const noexcept override;

private:
    struct Receipt final
    {
        runtime::OperationId operation_id;
        runtime::AttemptId attempt_id;
        runtime::execution::ExecutionOutcome outcome;
        bool completed;
        std::shared_ptr<const runtime::execution::ExecutionEvidence> evidence;
        runtime::execution::ExecutionEffectDisposition effect_disposition;
    };

    [[nodiscard]]
    static runtime::execution::ExecutionOutcome mapSimulationStatus(WarehouseSimulationStatus status) noexcept;

    WarehouseSimulator& simulator_;

    // V1 is single-process and sequential.
    // The key is the AttemptId's string value.
    std::vector<Receipt> receipts_;
};

} // namespace runtime::warehouse
