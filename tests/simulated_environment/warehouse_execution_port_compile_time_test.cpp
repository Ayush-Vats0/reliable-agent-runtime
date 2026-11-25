#include <type_traits>

#include "runtime/execution/environment_execution_port.hpp"
#include "runtime/simulated_environment/warehouse_execution_port.hpp"

static_assert(std::is_base_of_v<runtime::execution::EnvironmentExecutionPort, runtime::warehouse::WarehouseExecutionPort>);

static_assert(std::is_constructible_v<runtime::warehouse::WarehouseExecutionPort, runtime::warehouse::WarehouseSimulator&>);

static_assert(!std::is_copy_constructible_v<runtime::warehouse::WarehouseExecutionPort>);

static_assert(!std::is_copy_assignable_v<runtime::warehouse::WarehouseExecutionPort>);

static_assert(!std::is_move_constructible_v<runtime::warehouse::WarehouseExecutionPort>);

static_assert(!std::is_move_assignable_v<runtime::warehouse::WarehouseExecutionPort>);

