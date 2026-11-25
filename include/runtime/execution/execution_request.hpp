#pragma once

#include <memory>
#include <stdexcept>
#include <utility>

#include "runtime/operation/operation_id.hpp"
#include "runtime/operation/attempt_id.hpp"
#include "runtime/common/validated_action.hpp"

namespace runtime::execution
{

class ExecutionRequest final
{
public:
    ExecutionRequest(const runtime::OperationId& operation_id, const runtime::AttemptId& attempt_id,
    std::shared_ptr<const runtime::common::ValidatedAction> validated_action)
        : operation_id_(operation_id), attempt_id_(attempt_id), validated_action_(std::move(validated_action))
    {
        if (!validated_action_)
        {
            throw std::invalid_argument("ExecutionRequest requires a validated action");
        }
    }

    ExecutionRequest(const ExecutionRequest&) = default;
    ExecutionRequest(ExecutionRequest&&) noexcept = default;

    ExecutionRequest& operator=(const ExecutionRequest&) = delete;
    ExecutionRequest& operator=(ExecutionRequest&&) = delete;

    [[nodiscard]]
    const runtime::OperationId& operationId() const noexcept
    {
        return operation_id_;
    }

    [[nodiscard]]
    const runtime::AttemptId& attemptId() const noexcept
    {
        return attempt_id_;
    }

    [[nodiscard]]
    const std::shared_ptr<const runtime::common::ValidatedAction>& validatedAction() const noexcept
    {
        return validated_action_;
    }

private:
    const runtime::OperationId operation_id_;
    const runtime::AttemptId attempt_id_;
    const std::shared_ptr<const runtime::common::ValidatedAction>
        validated_action_;
};

} // namespace runtime::execution
