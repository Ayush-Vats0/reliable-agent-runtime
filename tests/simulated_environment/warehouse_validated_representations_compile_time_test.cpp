#include <memory>
#include <type_traits>

#include "runtime/common/validated_action.hpp"
#include "runtime/common/validated_expected_outcome.hpp"

#include "runtime/simulated_environment/warehouse_action_payload.hpp"
#include "runtime/simulated_environment/warehouse_expected_outcome.hpp"

#include "runtime/simulated_environment/warehouse_validated_action.hpp"
#include "runtime/simulated_environment/warehouse_validated_expected_outcome.hpp"

namespace
{

using runtime::common::ValidatedAction;
using runtime::common::ValidatedExpectedOutcome;

using runtime::warehouse::WarehouseActionPayload;
using runtime::warehouse::WarehouseExpectedOutcome;

using runtime::warehouse::WarehouseValidatedAction;
using runtime::warehouse::WarehouseValidatedExpectedOutcome;

static_assert(std::is_base_of_v<ValidatedAction, WarehouseValidatedAction>);

static_assert(std::is_base_of_v<ValidatedExpectedOutcome, WarehouseValidatedExpectedOutcome>);

static_assert(!std::is_default_constructible_v<WarehouseValidatedAction>);

static_assert(!std::is_default_constructible_v<WarehouseValidatedExpectedOutcome>);

static_assert(!std::is_copy_assignable_v<WarehouseValidatedAction>);

static_assert(!std::is_move_assignable_v<WarehouseValidatedAction>);

static_assert(!std::is_copy_assignable_v<WarehouseValidatedExpectedOutcome>);

static_assert(!std::is_move_assignable_v<WarehouseValidatedExpectedOutcome>);

static_assert(std::is_same_v<decltype(std::declval<const WarehouseValidatedAction&>().warehousePayload()), const std::shared_ptr<const WarehouseActionPayload>&>);

static_assert(std::is_same_v<
              decltype(std::declval<const WarehouseValidatedExpectedOutcome&>().warehouseExpectedOutcome()), const std::shared_ptr<const WarehouseExpectedOutcome>&>);

} // namespace

