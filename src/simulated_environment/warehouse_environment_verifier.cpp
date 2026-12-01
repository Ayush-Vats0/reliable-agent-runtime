#include "runtime/simulated_environment/warehouse_environment_verifier.hpp"

#include "runtime/simulated_environment/warehouse_execution_evidence.hpp"
#include "runtime/simulated_environment/warehouse_expected_outcomes.hpp"
#include "runtime/simulated_environment/warehouse_validated_expected_outcome.hpp"

namespace runtime::warehouse
{

runtime::verification::VerificationResult WarehouseEnvironmentVerifier::verify(const runtime::OperationId& operation_id, const runtime::AttemptId& attempt_id,
    const runtime::common::ValidatedExpectedOutcome& expected_outcome, const std::shared_ptr<const runtime::execution::ExecutionEvidence>& evidence) const
{
    using runtime::verification::VerificationOutcome;
    using runtime::verification::VerificationResult;

    // Missing evidence is insufficient to establish the expected outcome.
    if (!evidence)
    {
        return VerificationResult(operation_id, attempt_id, VerificationOutcome::UNABLE_TO_VERIFY);
    }

    const auto* warehouse_expected = dynamic_cast<const WarehouseValidatedExpectedOutcome*>(&expected_outcome);

    if (warehouse_expected == nullptr)
    {
        return VerificationResult(operation_id, attempt_id, VerificationOutcome::ERROR);
    }

    const auto& expected_payload = warehouse_expected->warehouseExpectedOutcome();

    if (!expected_payload)
    {
        return VerificationResult(operation_id, attempt_id, VerificationOutcome::ERROR);
    }

    // Inventory verification.
    if (const auto* inventory_expected = dynamic_cast<const InventoryQuantityExpectedOutcome*>(expected_payload.get()))
    {
        const auto* inventory_evidence = dynamic_cast<const WarehouseInventoryEvidence*>(evidence.get());

        if (inventory_evidence == nullptr)
        {
            return VerificationResult(operation_id, attempt_id, VerificationOutcome::ERROR);
        }

        // Evidence must describe the expected SKU and location.
        if (inventory_evidence->skuId() != inventory_expected->skuId() || inventory_evidence->locationId() != inventory_expected->locationId())
        {
            return VerificationResult(operation_id, attempt_id, VerificationOutcome::ERROR);
        }

        const VerificationOutcome outcome = inventory_evidence->observedQuantity() == inventory_expected->expectedQuantity()
                ? VerificationOutcome::MATCH : VerificationOutcome::MISMATCH;

        return VerificationResult(operation_id, attempt_id, outcome);
    }

    // Transfer verification.
    if (const auto* transfer_expected = dynamic_cast<const TransferExpectedOutcome*>(expected_payload.get()))
    {
        const auto* transfer_evidence = dynamic_cast<const WarehouseTransferEvidence*>(evidence.get());

        if (transfer_evidence == nullptr)
        {
            return VerificationResult(operation_id, attempt_id, VerificationOutcome::ERROR);
        }

        // Evidence must describe the expected SKU and both locations.
        if (transfer_evidence->skuId() != transfer_expected->skuId() || transfer_evidence->sourceLocationId() != transfer_expected->sourceLocationId() ||
            transfer_evidence->destinationLocationId() != transfer_expected->destinationLocationId())
        {
            return VerificationResult(operation_id, attempt_id, VerificationOutcome::ERROR);
        }

        const bool source_matches = transfer_evidence->observedSourceQuantity() == transfer_expected->expectedSourceQuantity();

        const bool destination_matches = transfer_evidence->observedDestinationQuantity() == transfer_expected->expectedDestinationQuantity();

        const VerificationOutcome outcome = source_matches && destination_matches ? VerificationOutcome::MATCH : VerificationOutcome::MISMATCH;

        return VerificationResult(operation_id, attempt_id, outcome);
    }

    return VerificationResult(operation_id, attempt_id, VerificationOutcome::ERROR);
}

} // namespace runtime::warehouse
