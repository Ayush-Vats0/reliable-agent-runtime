#pragma once

#include <memory>
#include <utility>

#include "runtime/operation/operation_id.hpp"
#include "runtime/operation/attempt_id.hpp"
#include "runtime/execution/execution_outcome.hpp"
#include "runtime/execution/execution_effect_disposition.hpp"
#include "runtime/execution/execution_evidence.hpp"

namespace runtime::execution
{

class ExecutionResult final
{
public:
    ExecutionResult(
        const runtime::OperationId& operation_id,
        const runtime::AttemptId& attempt_id,
        ExecutionOutcome outcome,
        std::shared_ptr<const ExecutionEvidence> evidence = {},
        ExecutionEffectDisposition effect_disposition = ExecutionEffectDisposition::EFFECT_UNKNOWN)
        : operation_id_(operation_id),
          attempt_id_(attempt_id),
          outcome_(outcome),
          evidence_(std::move(evidence)),
          effect_disposition_(effect_disposition)
    {
    }

    ExecutionResult(const ExecutionResult&) = default;
    ExecutionResult(ExecutionResult&&) noexcept = default;

    ExecutionResult& operator=(const ExecutionResult&) = delete;
    ExecutionResult& operator=(ExecutionResult&&) = delete;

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
    ExecutionOutcome outcome() const noexcept
    {
        return outcome_;
    }

    [[nodiscard]]
    const std::shared_ptr<const ExecutionEvidence>& evidence() const noexcept
    {
        return evidence_;
    }

    [[nodiscard]]
    ExecutionEffectDisposition effectDisposition() const noexcept
    {
        return effect_disposition_;
    }

private:
    const runtime::OperationId operation_id_;
    const runtime::AttemptId attempt_id_;
    const ExecutionOutcome outcome_;
    const std::shared_ptr<const ExecutionEvidence> evidence_;
    const ExecutionEffectDisposition effect_disposition_;
};

} // namespace runtime::execution
