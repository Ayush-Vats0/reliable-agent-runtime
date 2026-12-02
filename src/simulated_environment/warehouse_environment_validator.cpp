#include "runtime/simulated_environment/warehouse_environment_validator.hpp"
#include "runtime/common/action_type_id.hpp"
#include "runtime/simulated_environment/warehouse_action_payload.hpp"
#include "runtime/simulated_environment/warehouse_action_payloads.hpp"
#include "runtime/simulated_environment/warehouse_expected_outcome.hpp"
#include "runtime/simulated_environment/warehouse_expected_outcomes.hpp"
#include "runtime/simulated_environment/warehouse_validated_action.hpp"
#include "runtime/simulated_environment/warehouse_validated_expected_outcome.hpp"
#include "runtime/simulated_environment/warehouse_simulator.hpp"
#include <algorithm>
#include <cctype>
#include <memory>
#include <string>
#include <utility>

namespace runtime::warehouse
{

namespace
{

bool isValidIdentifier(const std::string& value)
{
    if (value.empty())
    {
        return false;
    }

    return std::none_of(value.begin(), value.end(), [](unsigned char character) {return std::isspace(character) != 0;});
}

runtime::environment::PreconditionsCheckResult makePreconditionPass()
{
    return {runtime::environment::PreconditionsStatus::PASS, {}};
}

runtime::environment::PreconditionsCheckResult makePreconditionFail(std::string reason_code)
{
    return {runtime::environment::PreconditionsStatus::FAIL, {std::move(reason_code)}};
}

runtime::environment::PreconditionsCheckResult makePreconditionError(std::string reason_code)
{
    return {runtime::environment::PreconditionsStatus::ERROR, {std::move(reason_code)}};
}

runtime::environment::PreconditionsCheckResult checkSkuAndLocation(const runtime::warehouse::WarehouseSimulator& simulator, const std::string& sku_id,
    const std::string& location_id)
{
    if (!simulator.hasSku(sku_id))
    {
        return makePreconditionFail("SKU_NOT_REGISTERED");
    }

    if (!simulator.hasLocation(location_id))
    {
        return makePreconditionFail("LOCATION_NOT_REGISTERED");
    }

    return makePreconditionPass();
}

} // namespace

WarehouseEnvironmentValidator::WarehouseEnvironmentValidator(const WarehouseSimulator& simulator) noexcept : simulator_(simulator)
{
}

runtime::environment::RequestValidationResult WarehouseEnvironmentValidator::validateRequest(const runtime::ActionIntent& intent) const
{
    runtime::environment::RequestValidationResult result;

    const auto reject = [&result](const std::string& reason_code)
    {
        result.status = runtime::environment::RequestValidationStatus::REJECTED;

        result.reason_codes.push_back(reason_code);
    };

    // ------------------------------------------------------------
    // 1. Validate the common request envelope.
    // ------------------------------------------------------------

    if (!intent.actionPayload())
    {
        reject("REQUEST_ACTION_PAYLOAD_MISSING");
    }

    if (!intent.expectedOutcome())
    {
        reject("REQUEST_EXPECTED_OUTCOME_MISSING");
    }

    if (!result.reason_codes.empty())
    {
        return result;
    }

    // ------------------------------------------------------------
    // 2. Validate the environment-specific payload contracts.
    // ------------------------------------------------------------

    const auto warehouse_payload = std::dynamic_pointer_cast<const WarehouseActionPayload>(intent.actionPayload());

    if (!warehouse_payload)
    {
        reject("WAREHOUSE_ACTION_PAYLOAD_UNSUPPORTED");
        return result;
    }

    const auto warehouse_expected_outcome = std::dynamic_pointer_cast<const WarehouseExpectedOutcome>(intent.expectedOutcome());

    if (!warehouse_expected_outcome)
    {
        reject("WAREHOUSE_EXPECTED_OUTCOME_UNSUPPORTED");
        return result;
    }

    // ------------------------------------------------------------
    // 3. Validate concrete action type, fields, and outcome
    //    compatibility.
    // ------------------------------------------------------------

    std::string policy_action_type_id;

    switch (warehouse_payload->actionType())
    {
        case WarehouseActionType::INSPECT_INVENTORY:
        {
            const auto action = std::dynamic_pointer_cast<const InspectInventoryAction>(warehouse_payload);

            if (!action)
            {
                reject("WAREHOUSE_ACTION_TYPE_PAYLOAD_MISMATCH");
                break;
            }

            policy_action_type_id = "warehouse.inspect_inventory";

            if (!isValidIdentifier(action->skuId()) || !isValidIdentifier(action->locationId()))
            {
                reject("WAREHOUSE_ACTION_IDENTIFIER_INVALID");
            }

            const auto expected = std::dynamic_pointer_cast<const InventoryQuantityExpectedOutcome>(warehouse_expected_outcome);

            if (!expected)
            {
                reject("WAREHOUSE_EXPECTED_OUTCOME_TYPE_MISMATCH");
                break;
            }

            if (expected->skuId() != action->skuId() || expected->locationId() != action->locationId())
            {
                reject("WAREHOUSE_EXPECTED_OUTCOME_TARGET_MISMATCH");
            }

            break;
        }

        case WarehouseActionType::RECEIVE_STOCK:
        {
            const auto action = std::dynamic_pointer_cast<const ReceiveStockAction>(warehouse_payload);

            if (!action)
            {
                reject("WAREHOUSE_ACTION_TYPE_PAYLOAD_MISMATCH");
                break;
            }

            policy_action_type_id = "warehouse.receive_stock";

            if (!isValidIdentifier(action->skuId()) || !isValidIdentifier(action->locationId()))
            {
                reject("WAREHOUSE_ACTION_IDENTIFIER_INVALID");
            }

            if (action->quantity() == 0)
            {
                reject("WAREHOUSE_ACTION_QUANTITY_ZERO");
            }

            const auto expected = std::dynamic_pointer_cast<const InventoryQuantityExpectedOutcome>(warehouse_expected_outcome);

            if (!expected)
            {
                reject("WAREHOUSE_EXPECTED_OUTCOME_TYPE_MISMATCH");
                break;
            }

            if (expected->skuId() != action->skuId() || expected->locationId() != action->locationId())
            {
                reject("WAREHOUSE_EXPECTED_OUTCOME_TARGET_MISMATCH");
            }

            break;
        }

        case WarehouseActionType::PICK_STOCK:
        {
            const auto action = std::dynamic_pointer_cast<const PickStockAction>(warehouse_payload);

            if (!action)
            {
                reject("WAREHOUSE_ACTION_TYPE_PAYLOAD_MISMATCH");
                break;
            }

            policy_action_type_id = "warehouse.pick_stock";

            if (!isValidIdentifier(action->skuId()) || !isValidIdentifier(action->locationId()))
            {
                reject("WAREHOUSE_ACTION_IDENTIFIER_INVALID");
            }

            if (action->quantity() == 0)
            {
                reject("WAREHOUSE_ACTION_QUANTITY_ZERO");
            }

            const auto expected = std::dynamic_pointer_cast<const InventoryQuantityExpectedOutcome>(warehouse_expected_outcome);

            if (!expected)
            {
                reject("WAREHOUSE_EXPECTED_OUTCOME_TYPE_MISMATCH");
                break;
            }

            if (expected->skuId() != action->skuId() || expected->locationId() != action->locationId())
            {
                reject("WAREHOUSE_EXPECTED_OUTCOME_TARGET_MISMATCH");
            }

            break;
        }

        case WarehouseActionType::TRANSFER_STOCK:
        {
            const auto action = std::dynamic_pointer_cast<const TransferStockAction>(warehouse_payload);

            if (!action)
            {
                reject("WAREHOUSE_ACTION_TYPE_PAYLOAD_MISMATCH");
                break;
            }

            policy_action_type_id = "warehouse.transfer_stock";

            if (!isValidIdentifier(action->skuId()) || !isValidIdentifier(action->sourceLocationId()) || !isValidIdentifier(action->destinationLocationId()))
            {
                reject("WAREHOUSE_ACTION_IDENTIFIER_INVALID");
            }

            if (action->sourceLocationId() == action->destinationLocationId())
            {
                reject("WAREHOUSE_TRANSFER_LOCATIONS_IDENTICAL");
            }

            if (action->quantity() == 0)
            {
                reject("WAREHOUSE_ACTION_QUANTITY_ZERO");
            }

            const auto expected = std::dynamic_pointer_cast<const TransferExpectedOutcome>(warehouse_expected_outcome);

            if (!expected)
            {
                reject("WAREHOUSE_EXPECTED_OUTCOME_TYPE_MISMATCH");
                break;
            }

            if (expected->skuId() != action->skuId() || expected->sourceLocationId() != action->sourceLocationId() ||
                expected->destinationLocationId() != action->destinationLocationId())
            {
                reject("WAREHOUSE_EXPECTED_OUTCOME_TARGET_MISMATCH");
            }

            if (expected->sourceLocationId() == expected->destinationLocationId())
            {
                reject("WAREHOUSE_EXPECTED_TRANSFER_LOCATIONS_IDENTICAL");
            }

            break;
        }

        default:
        {
            reject("WAREHOUSE_ACTION_TYPE_UNSUPPORTED");
            break;
        }
    }

    // ------------------------------------------------------------
    // 4. Return rejection without producing validated representations.
    // ------------------------------------------------------------

    if (!result.reason_codes.empty())
    {
        return result;
    }

    // ------------------------------------------------------------
    // 5. Produce validated representations and policy context.
    // ------------------------------------------------------------

    result.validated_action = std::shared_ptr<const runtime::common::ValidatedAction>(new WarehouseValidatedAction(warehouse_payload));

    result.validated_expected_outcome = std::shared_ptr<
                                        const runtime::common::ValidatedExpectedOutcome>(new WarehouseValidatedExpectedOutcome(warehouse_expected_outcome));

    result.policy_context.emplace(runtime::common::ActionTypeId(std::move(policy_action_type_id)));

    result.status = runtime::environment::RequestValidationStatus::VALID;

    return result;
}


runtime::environment::PreconditionsCheckResult WarehouseEnvironmentValidator::checkPreconditions(const runtime::common::ValidatedAction& action) const
{
    using runtime::environment::PreconditionsStatus;

    const auto* validated_action = dynamic_cast<const WarehouseValidatedAction*>(&action);

    if (validated_action == nullptr)
    {
        return makePreconditionError("INCOMPATIBLE_VALIDATED_ACTION");
    }

    const auto& payload_pointer = validated_action->warehousePayload();

    if (!payload_pointer)
    {
        return makePreconditionError("NULL_WAREHOUSE_ACTION_PAYLOAD");
    }

    const WarehouseActionPayload& payload = *payload_pointer;

    // ---------------------------------------------------------
    // INSPECT_INVENTORY
    // ---------------------------------------------------------

    if (const auto* inspect = dynamic_cast<const InspectInventoryAction*>(&payload))
    {
        return checkSkuAndLocation(simulator_, inspect->skuId(), inspect->locationId());
    }

    // ---------------------------------------------------------
    // RECEIVE_STOCK
    // ---------------------------------------------------------

    if (const auto* receive = dynamic_cast<const ReceiveStockAction*>(&payload))
    {
        const auto registration_result = checkSkuAndLocation(simulator_, receive->skuId(), receive->locationId());

        if (registration_result.status != PreconditionsStatus::PASS)
        {
            return registration_result;
        }

        const auto occupancy = simulator_.locationOccupancy(receive->locationId());

        const auto capacity = simulator_.locationCapacity(receive->locationId());

        if (!occupancy || !capacity)
        {
            return makePreconditionError("LOCATION_STATE_UNAVAILABLE");
        }

        if (*occupancy > *capacity)
        {
            return makePreconditionError("LOCATION_OCCUPANCY_EXCEEDS_CAPACITY");
        }

        const WarehouseSimulator::Quantity available_capacity = *capacity - *occupancy;

        if (receive->quantity() > available_capacity)
        {
            return makePreconditionFail("DESTINATION_CAPACITY_EXCEEDED");
        }

        return makePreconditionPass();
    }

    // ---------------------------------------------------------
    // PICK_STOCK
    // ---------------------------------------------------------

    if (const auto* pick = dynamic_cast<const PickStockAction*>(&payload))
    {
        const auto registration_result = checkSkuAndLocation(simulator_, pick->skuId(), pick->locationId());

        if (registration_result.status != PreconditionsStatus::PASS)
        {
            return registration_result;
        }

        const auto inventory = simulator_.inventoryQuantity(pick->skuId(), pick->locationId());

        if (!inventory)
        {
            return makePreconditionError("INVENTORY_STATE_UNAVAILABLE");
        }

        if (*inventory < pick->quantity())
        {
            return makePreconditionFail("INSUFFICIENT_INVENTORY");
        }

        return makePreconditionPass();
    }

    // ---------------------------------------------------------
    // TRANSFER_STOCK
    // ---------------------------------------------------------

    if (const auto* transfer = dynamic_cast<const TransferStockAction*>(&payload))
    {
        if (transfer->sourceLocationId() == transfer->destinationLocationId())
        {
            return makePreconditionError("VALIDATED_TRANSFER_HAS_IDENTICAL_LOCATIONS");
        }

        const auto source_registration_result = checkSkuAndLocation(simulator_, transfer->skuId(), transfer->sourceLocationId());

        if (source_registration_result.status != PreconditionsStatus::PASS)
        {
            return source_registration_result;
        }

        const auto destination_registration_result = checkSkuAndLocation(simulator_, transfer->skuId(), transfer->destinationLocationId());

        if (destination_registration_result.status != PreconditionsStatus::PASS)
        {
            return destination_registration_result;
        }

        const auto source_inventory = simulator_.inventoryQuantity(transfer->skuId(), transfer->sourceLocationId());

        if (!source_inventory)
        {
            return makePreconditionError("SOURCE_INVENTORY_STATE_UNAVAILABLE");
        }

        if (*source_inventory < transfer->quantity())
        {
            return makePreconditionFail("INSUFFICIENT_SOURCE_INVENTORY");
        }

        const auto destination_occupancy = simulator_.locationOccupancy(transfer->destinationLocationId());

        const auto destination_capacity = simulator_.locationCapacity(transfer->destinationLocationId());

        if (!destination_occupancy || !destination_capacity)
        {
            return makePreconditionError("DESTINATION_LOCATION_STATE_UNAVAILABLE");
        }

        if (*destination_occupancy > *destination_capacity)
        {
            return makePreconditionError("DESTINATION_OCCUPANCY_EXCEEDS_CAPACITY");
        }

        const WarehouseSimulator::Quantity available_capacity = *destination_capacity - *destination_occupancy;

        if (transfer->quantity() > available_capacity)
        {
            return makePreconditionFail("DESTINATION_CAPACITY_EXCEEDED");
        }

        return makePreconditionPass();
    }

    return makePreconditionError("UNSUPPORTED_WAREHOUSE_ACTION_PAYLOAD");
}

} // namespace runtime::warehouse
