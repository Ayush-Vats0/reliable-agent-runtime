#include "runtime/simulated_environment/warehouse_execution_port.hpp"

#include <algorithm>
#include <exception>
#include <memory>

#include "runtime/simulated_environment/warehouse_validated_action.hpp"

namespace runtime::warehouse
{

WarehouseExecutionPort::WarehouseExecutionPort(WarehouseSimulator& simulator) noexcept : simulator_(simulator)
{
}

runtime::execution::ExecutionOutcome WarehouseExecutionPort::mapSimulationStatus(WarehouseSimulationStatus status) noexcept
{
    using runtime::execution::ExecutionOutcome;

    switch (status)
    {
        case WarehouseSimulationStatus::SUCCEEDED:
            return ExecutionOutcome::CONFIRMED_SUCCESS;

        case WarehouseSimulationStatus::INVALID_ACTION:
        case WarehouseSimulationStatus::SKU_NOT_REGISTERED:
        case WarehouseSimulationStatus::LOCATION_NOT_REGISTERED:
        case WarehouseSimulationStatus::INSUFFICIENT_STOCK:
        case WarehouseSimulationStatus::CAPACITY_EXCEEDED:
            return ExecutionOutcome::CONFIRMED_FAILURE;

        case WarehouseSimulationStatus::STATE_INCONSISTENT:
            return ExecutionOutcome::UNKNOWN;
    }

    return ExecutionOutcome::UNKNOWN;
}

runtime::execution::ExecutionResult WarehouseExecutionPort::execute(const runtime::execution::ExecutionRequest& request)
{
    using runtime::execution::ExecutionOutcome;
    using runtime::execution::ExecutionResult;

    const auto existing_receipt = std::find_if(receipts_.begin(), receipts_.end(), [&request](const Receipt& receipt)
        {
            return receipt.attempt_id == request.attemptId();
        });

    if (existing_receipt != receipts_.end())
    {
        if (!(existing_receipt->operation_id == request.operationId()))
        {
            return ExecutionResult(request.operationId(), request.attemptId(), ExecutionOutcome::UNKNOWN);
        }

        return ExecutionResult(existing_receipt->operation_id, existing_receipt->attempt_id, existing_receipt->completed
               ? existing_receipt->outcome : ExecutionOutcome::UNKNOWN, existing_receipt->evidence);
    }

    // Reserve the AttemptId before invoking the simulator.
    // A repeated request must not execute this attempt again.
    receipts_.push_back(Receipt{request.operationId(), request.attemptId(), ExecutionOutcome::UNKNOWN, false});

    Receipt& receipt = receipts_.back();

    const auto warehouse_action = std::dynamic_pointer_cast<const WarehouseValidatedAction> (request.validatedAction());

    if (!warehouse_action)
    {
        receipt.outcome = ExecutionOutcome::CONFIRMED_FAILURE;
        receipt.completed = true;

        return ExecutionResult(receipt.operation_id, receipt.attempt_id, receipt.outcome);
    }

    const auto& payload = warehouse_action->warehousePayload();

    if (!payload)
    {
        receipt.outcome = ExecutionOutcome::CONFIRMED_FAILURE;
        receipt.completed = true;

        return ExecutionResult(receipt.operation_id, receipt.attempt_id, receipt.outcome);
    }

    try
    {
        const WarehouseSimulationResult simulation_result = simulator_.executeAction(*payload);

        receipt.outcome = mapSimulationStatus(simulation_result.status());

        if (receipt.outcome == ExecutionOutcome::CONFIRMED_SUCCESS)
        {
            receipt.evidence = simulation_result.evidence();
        }

        receipt.completed = true;
    }
    catch (...)
    {
        // The simulator may have changed state before an exception.
        // Preserve uncertainty and prohibit re-execution of this attempt.
        receipt.outcome = ExecutionOutcome::UNKNOWN;
        receipt.completed = true;
    }

    return ExecutionResult(receipt.operation_id, receipt.attempt_id, receipt.outcome, receipt.evidence);
}

std::optional<runtime::execution::ExecutionResult> WarehouseExecutionPort::queryResult(const runtime::OperationId& operation_id,
    const runtime::AttemptId& attempt_id) const
{
    using runtime::execution::ExecutionResult;

    const auto receipt = std::find_if(receipts_.begin(), receipts_.end(), [&operation_id, &attempt_id](const Receipt& candidate)
        {
            return candidate.attempt_id == attempt_id && candidate.operation_id == operation_id;
        });

    if (receipt == receipts_.end())
    {
        return std::nullopt;
    }

    return ExecutionResult(receipt->operation_id, receipt->attempt_id, receipt->completed ? receipt->outcome : runtime::execution::ExecutionOutcome::UNKNOWN,
           receipt->evidence);
}

} // namespace runtime::warehouse
