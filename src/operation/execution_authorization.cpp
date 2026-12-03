#include "runtime/execution/execution_authorization.hpp"

#include <stdexcept>
#include <utility>

namespace runtime
{

ExecutionAuthorization::ExecutionAuthorization(const OperationId& operation_id, const AttemptId& attempt_id, std::uint32_t attempt_number,
    std::shared_ptr<const common::ValidatedAction> validated_action)
    : operation_id(operation_id), attempt_id(attempt_id), attempt_number(attempt_number), validated_action(std::move(validated_action)), consumed(false)
{
    if (this->attempt_number == 0)
    {
        throw std::invalid_argument("ExecutionAuthorization requires a positive attempt number");
    }

    if (!this->validated_action)
    {
        throw std::invalid_argument("ExecutionAuthorization requires a validated action");
    }
}

const OperationId& ExecutionAuthorization::getOperationId() const
{
    return operation_id;
}

const AttemptId& ExecutionAuthorization::getAttemptId() const
{
    return attempt_id;
}

std::uint32_t ExecutionAuthorization::getAttemptNumber() const
{
    return attempt_number;
}

const std::shared_ptr<const common::ValidatedAction>& ExecutionAuthorization::getValidatedAction() const
{
    return validated_action;
}

bool ExecutionAuthorization::tryConsume()
{
    if (consumed)
    {
        return false;
    }

    consumed = true;
    return true;
}

} // namespace runtime
