#ifndef RUNTIME_RECONCILIATION_CONTEXT_HPP
#define RUNTIME_RECONCILIATION_CONTEXT_HPP

#include <cstdint>

#include "runtime/common/time_point.hpp"
#include "runtime/operation/operation_id.hpp"
#include "runtime/operation/attempt_id.hpp"

namespace runtime::recovery
{

class ReconciliationContext final
{
public:

    ReconciliationContext(
        const runtime::OperationId& operation_id,
        const runtime::AttemptId& attempt_id,
        std::uint32_t queries_performed,
        runtime::TimePoint processing_started_at
    )
        : operation_id_(operation_id),
          attempt_id_(attempt_id),
          queries_performed_(queries_performed),
          processing_started_at_(processing_started_at)
    {
    }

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
    std::uint32_t queriesPerformed() const noexcept
    {
        return queries_performed_;
    }

    [[nodiscard]]
    runtime::TimePoint processingStartedAt() const noexcept
    {
        return processing_started_at_;
    }

private:

    runtime::OperationId operation_id_;
    runtime::AttemptId attempt_id_;
    std::uint32_t queries_performed_;
    runtime::TimePoint processing_started_at_;
};

}

#endif
