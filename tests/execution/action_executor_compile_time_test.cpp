#include "runtime/execution/action_executor.hpp"

#include <type_traits>
#include <utility>

using runtime::ExecutionAuthorization;

using runtime::execution::ActionExecutor;
using runtime::execution::EnvironmentExecutionPort;
using runtime::execution::ExecutionRequest;
using runtime::execution::ExecutionResult;

// Constructor must accept a borrowed execution port.
static_assert(std::is_constructible<ActionExecutor, EnvironmentExecutionPort&>::value, "ActionExecutor must be constructible from an execution port reference.");

// ActionExecutor must not be copyable.
static_assert(!std::is_copy_constructible<ActionExecutor>::value, "ActionExecutor must not be copy constructible.");

static_assert(!std::is_copy_assignable<ActionExecutor>::value, "ActionExecutor must not be copy assignable.");

// ActionExecutor must not be movable.
static_assert(!std::is_move_constructible<ActionExecutor>::value, "ActionExecutor must not be move constructible.");

static_assert(!std::is_move_assignable<ActionExecutor>::value, "ActionExecutor must not be move assignable.");

// Execute signature must accept a request and mutable authorization.
static_assert(std::is_same<decltype(std::declval<ActionExecutor&>().execute(std::declval<const ExecutionRequest&>(), std::declval<ExecutionAuthorization&>())),
        ExecutionResult>::value, "ActionExecutor::execute must return ExecutionResult.");
