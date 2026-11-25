#include "runtime/execution/environment_execution_port.hpp"

#include <type_traits>

using runtime::execution::EnvironmentExecutionPort;

static_assert(std::is_abstract_v<EnvironmentExecutionPort>);
static_assert(std::has_virtual_destructor_v<EnvironmentExecutionPort>);

