#include "runtime/execution/environment_execution_port.hpp"
#include <type_traits>
#include "runtime/execution/executor_health_status.hpp"
#include <utility>

using runtime::execution::ExecutorHealthStatus;
using runtime::execution::EnvironmentExecutionPort;

static_assert(std::is_same_v<decltype(std::declval<const EnvironmentExecutionPort&>().queryExecutorHealthStatus()), ExecutorHealthStatus>);
static_assert(std::is_abstract_v<EnvironmentExecutionPort>);
static_assert(std::has_virtual_destructor_v<EnvironmentExecutionPort>);

