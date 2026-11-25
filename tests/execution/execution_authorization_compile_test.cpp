#include "runtime/execution/execution_authorization.hpp"

#include <type_traits>

namespace runtime
{

class RuntimeController
{
public:

    static ExecutionAuthorization createAuthorization(const OperationId& operation_id, const AttemptId& attempt_id)
    {
        return ExecutionAuthorization(operation_id, attempt_id);
    }

};

}

using runtime::ExecutionAuthorization;
using runtime::OperationId;
using runtime::AttemptId;

// Non-copyable.
static_assert(!std::is_copy_constructible<ExecutionAuthorization>::value, "ExecutionAuthorization must not be copy constructible.");

static_assert(!std::is_copy_assignable<ExecutionAuthorization>::value, "ExecutionAuthorization must not be copy assignable.");

// Non-movable.
static_assert(!std::is_move_constructible<ExecutionAuthorization>::value, "ExecutionAuthorization must not be move constructible.");

static_assert(!std::is_move_assignable<ExecutionAuthorization>::value, "ExecutionAuthorization must not be move assignable.");

// Getter return types.
static_assert(std::is_same<decltype(std::declval<const ExecutionAuthorization&>().getOperationId()), const OperationId&>::value,
    "getOperationId() must return const OperationId&.");

static_assert(std::is_same<decltype(std::declval<const ExecutionAuthorization&>().getAttemptId()), const AttemptId&>::value,
    "getAttemptId() must return const AttemptId&.");

// Consumption interface.
static_assert(std::is_same<decltype(std::declval<ExecutionAuthorization&>().tryConsume()), bool > ::value, "tryConsume() must return bool.");
