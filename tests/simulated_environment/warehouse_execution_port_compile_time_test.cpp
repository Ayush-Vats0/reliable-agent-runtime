#include <type_traits>
#include "runtime/execution/environment_execution_port.hpp"
#include "runtime/simulated_environment/warehouse_execution_port.hpp"
#include <memory>
#include <utility>
#include "runtime/simulated_environment/warehouse_simulation_result.hpp"
#include "runtime/execution/executor_health_status.hpp"

static_assert(std::is_same_v<decltype(std::declval<const runtime::warehouse::WarehouseExecutionPort&>()
		.queryExecutorHealthStatus()), runtime::execution::ExecutorHealthStatus>);

static_assert(std::is_same_v<decltype(std::declval<const runtime::warehouse::WarehouseSimulator&>().executorHealthStatus()), runtime::execution::ExecutorHealthStatus>
);

using runtime::execution::ExecutionEffectDisposition;
using runtime::warehouse::WarehouseSimulationResult;
using runtime::warehouse::WarehouseSimulationStatus;

static_assert(std::is_constructible_v<
    WarehouseSimulationResult,
    WarehouseSimulationStatus,
    std::shared_ptr<const runtime::execution::ExecutionEvidence>,
    ExecutionEffectDisposition>);

static_assert(std::is_same_v<decltype(std::declval<const WarehouseSimulationResult&>().effectDisposition()), ExecutionEffectDisposition>);

static_assert(std::is_base_of_v<runtime::execution::EnvironmentExecutionPort, runtime::warehouse::WarehouseExecutionPort>);

static_assert(std::is_constructible_v<runtime::warehouse::WarehouseExecutionPort, runtime::warehouse::WarehouseSimulator&>);

static_assert(!std::is_copy_constructible_v<runtime::warehouse::WarehouseExecutionPort>);

static_assert(!std::is_copy_assignable_v<runtime::warehouse::WarehouseExecutionPort>);

static_assert(!std::is_move_constructible_v<runtime::warehouse::WarehouseExecutionPort>);

static_assert(!std::is_move_assignable_v<runtime::warehouse::WarehouseExecutionPort>);

