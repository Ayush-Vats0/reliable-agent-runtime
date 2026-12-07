#ifndef RUNTIME_RECOVERY_DECISION_CONTEXT_HPP
#define RUNTIME_RECOVERY_DECISION_CONTEXT_HPP

#include <cstdint>

#include "runtime/recovery/recovery_failure_class.hpp"
#include "runtime/recovery/retry_safety.hpp"

namespace runtime::recovery
{

class RecoveryDecisionContext final
{
public:

    RecoveryDecisionContext(RecoveryFailureClass failure_class, RetrySafety retry_safety, std::uint32_t attempts_used) noexcept
        : failure_class_(failure_class), retry_safety_(retry_safety), attempts_used_(attempts_used)
    {
    }

    [[nodiscard]]
    RecoveryFailureClass failureClass() const noexcept
    {
        return failure_class_;
    }

    [[nodiscard]]
    RetrySafety retrySafety() const noexcept
    {
        return retry_safety_;
    }

    [[nodiscard]]
    std::uint32_t attemptsUsed() const noexcept
    {
        return attempts_used_;
    }

private:

    RecoveryFailureClass failure_class_;
    RetrySafety retry_safety_;
    std::uint32_t attempts_used_;
};

}

#endif
