#include <type_traits>

#include "runtime/environment/environment_validator.hpp"

#include "runtime/simulated_environment/warehouse_environment_validator.hpp"

namespace
{

using runtime::environment::EnvironmentValidator;
using runtime::warehouse::WarehouseEnvironmentValidator;

static_assert(std::is_base_of_v<EnvironmentValidator, WarehouseEnvironmentValidator>);

static_assert(!std::is_abstract_v<WarehouseEnvironmentValidator>);

static_assert(std::is_constructible_v<WarehouseEnvironmentValidator, const runtime::warehouse::WarehouseSimulator&>);

static_assert(std::is_same_v<decltype(&WarehouseEnvironmentValidator::validateRequest),
              runtime::environment::RequestValidationResult (WarehouseEnvironmentValidator::*)(const runtime::ActionIntent&) const>);

static_assert(std::is_same_v<decltype(&WarehouseEnvironmentValidator::checkPreconditions), runtime::environment::PreconditionsCheckResult
              (WarehouseEnvironmentValidator::*)(const runtime::common::ValidatedAction&) const>);

} // namespace

