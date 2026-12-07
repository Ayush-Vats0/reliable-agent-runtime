#ifndef RUNTIME_RECONCILIATION_RESULT_HPP
#define RUNTIME_RECONCILIATION_RESULT_HPP

#include <optional>
#include <utility>
#include "runtime/execution/execution_result.hpp"

namespace runtime::recovery
{

class ReconciliationCoordinator;

enum class ReconciliationDisposition
{
    CONFIRMED_SUCCESS = 0,
    CONFIRMED_FAILURE = 1,
    PENDING = 2,
    UNKNOWN = 3,
    NO_RECORDED_RESULT = 4,
    QUERY_ERROR = 5,
    QUERY_LIMIT_EXHAUSTED = 6,
    PROCESSING_DURATION_EXHAUSTED = 7,
    INVALID_RESULT_IDENTITY = 8,
    INVALID_CONTEXT = 9,
    INVALID_EXECUTION_RESULT = 10,
    CONFIGURATION_ERROR = 11
};

class ReconciliationResult final
{
public:

    [[nodiscard]]
    ReconciliationDisposition disposition() const noexcept
    {
        return disposition_;
    }

    [[nodiscard]]
    const std::optional<runtime::execution::ExecutionResult>& executionResult() const noexcept
    {
        return execution_result_;
    }

    [[nodiscard]]
    bool queryPerformed() const noexcept
    {
        return query_performed_;
    }

private:

    ReconciliationResult(
        ReconciliationDisposition disposition,
        std::optional<runtime::execution::ExecutionResult> execution_result,
        bool query_performed
    )
        : disposition_(disposition),
          execution_result_(std::move(execution_result)),
          query_performed_(query_performed)
    {
    }

    ReconciliationDisposition disposition_;
    std::optional<runtime::execution::ExecutionResult> execution_result_;
    bool query_performed_;

    friend class ReconciliationCoordinator;
};

}

#endif
