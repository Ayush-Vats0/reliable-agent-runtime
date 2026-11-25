#include "runtime/simulated_environment/warehouse_environment_verifier.hpp"

#include "runtime/simulated_environment/warehouse_expected_outcomes.hpp"
#include "runtime/simulated_environment/warehouse_validated_expected_outcome.hpp"

namespace runtime::warehouse
{

WarehouseEnvironmentVerifier::WarehouseEnvironmentVerifier(const WarehouseSimulator& simulator) noexcept : simulator_(simulator)
{
}

runtime::verification::VerificationResult WarehouseEnvironmentVerifier::verify(const runtime::OperationId& operation_id, const runtime::AttemptId& attempt_id,
    const runtime::common::ValidatedExpectedOutcome& expected_outcome) const
{
    using runtime::verification::VerificationOutcome;
    using runtime::verification::VerificationResult;

    const auto* warehouse_expected = dynamic_cast<const WarehouseValidatedExpectedOutcome*> (&expected_outcome);

    if (warehouse_expected == nullptr)
    {
        return VerificationResult(operation_id, attempt_id, VerificationOutcome::ERROR);
    }

    const auto& expected_payload = warehouse_expected->warehouseExpectedOutcome();

    if (!expected_payload)
    {
        return VerificationResult(operation_id, attempt_id, VerificationOutcome::ERROR);
    }

    if (const auto* inventory_expected = dynamic_cast<const InventoryQuantityExpectedOutcome*> (expected_payload.get()))
    {
        const auto observed_quantity = simulator_.inventoryQuantity(inventory_expected->skuId(), inventory_expected->locationId());

        if (!observed_quantity.has_value())
        {
            return VerificationResult(operation_id, attempt_id, VerificationOutcome::ERROR);
        }

        const VerificationOutcome outcome = (*observed_quantity ==
              inventory_expected->expectedQuantity()) ? VerificationOutcome::SATISFIED : VerificationOutcome::MISMATCH;

        return VerificationResult(operation_id, attempt_id, outcome);
    }

    if (const auto* transfer_expected = dynamic_cast<const TransferExpectedOutcome*> (expected_payload.get()))
    {
        const auto observed_source_quantity = simulator_.inventoryQuantity(transfer_expected->skuId(), transfer_expected->sourceLocationId());

        const auto observed_destination_quantity = simulator_.inventoryQuantity(transfer_expected->skuId(), transfer_expected->destinationLocationId());

        if (!observed_source_quantity.has_value() || !observed_destination_quantity.has_value())
        {
            return VerificationResult(operation_id, attempt_id, VerificationOutcome::ERROR);
        }

        const bool source_matches = *observed_source_quantity == transfer_expected->expectedSourceQuantity();

        const bool destination_matches = *observed_destination_quantity == transfer_expected->expectedDestinationQuantity();

        const VerificationOutcome outcome = (source_matches && destination_matches) ? VerificationOutcome::SATISFIED : VerificationOutcome::MISMATCH;

        return VerificationResult(operation_id, attempt_id, outcome);
    }

    return VerificationResult(operation_id, attempt_id, VerificationOutcome::ERROR);
}

} // namespace runtime::warehouse
