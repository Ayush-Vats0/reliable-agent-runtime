#include "runtime/simulated_environment/warehouse_action_payloads.hpp"
#include "runtime/simulated_environment/warehouse_expected_outcomes.hpp"

#include <type_traits>

using namespace runtime::warehouse;

static_assert(std::is_final_v<InspectInventoryAction>);
static_assert(std::is_final_v<ReceiveStockAction>);
static_assert(std::is_final_v<PickStockAction>);
static_assert(std::is_final_v<TransferStockAction>);

static_assert(std::is_base_of_v<WarehouseActionPayload, InspectInventoryAction>);
static_assert(std::is_base_of_v<WarehouseActionPayload, ReceiveStockAction>);
static_assert(std::is_base_of_v<WarehouseActionPayload, PickStockAction>);
static_assert(std::is_base_of_v<WarehouseActionPayload, TransferStockAction>);

static_assert(std::is_base_of_v<WarehouseExpectedOutcome, InventoryQuantityExpectedOutcome>);

static_assert(std::is_base_of_v<WarehouseExpectedOutcome, TransferExpectedOutcome>);

static_assert(std::is_constructible_v<InspectInventoryAction, std::string, std::string>);

static_assert(std::is_constructible_v<TransferStockAction, std::string, std::string, std::string, std::uint64_t>);

