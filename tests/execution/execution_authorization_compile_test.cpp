#include "runtime/execution/execution_authorization.hpp"

#include <cstdint>
#include <memory>
#include <type_traits>
#include <utility>

namespace runtime
{

class RuntimeController
{
public:
    static ExecutionAuthorization createAuthorization(const OperationId& operation_id, const AttemptId& attempt_id, std::uint32_t attempt_number,
        std::shared_ptr<const common::ValidatedAction> validated_action)
    {
        return ExecutionAuthorization(operation_id, attempt_id, attempt_number, std::move(validated_action));
    }
};

}

using runtime::ExecutionAuthorization;
using runtime::OperationId;
using runtime::AttemptId;
using runtime::common::ValidatedAction;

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

static_assert(std::is_same<decltype(std::declval<const ExecutionAuthorization&>().getAttemptNumber()), std::uint32_t>::value,
    "getAttemptNumber() must return std::uint32_t.");

static_assert(std::is_same<decltype(std::declval<const ExecutionAuthorization&>().getValidatedAction()), const std::shared_ptr<const ValidatedAction>&>::value,
    "getValidatedAction() must return const shared_ptr reference.");

// Consumption interface.
static_assert(std::is_same<decltype(std::declval<ExecutionAuthorization&>().tryConsume()), bool>::value,
    "tryConsume() must return bool.");
