#ifndef RUNTIME_RECOVERY_DECISION_HPP
#define RUNTIME_RECOVERY_DECISION_HPP

namespace runtime::recovery
{

class RecoveryPolicy;

enum class RecoveryDecisionType
{
    RETRY_APPROVED = 0,
    RETRY_REJECTED = 1,
    RECONCILIATION_REQUIRED = 2
};

enum class RecoveryDecisionReason
{
    RETRY_ELIGIBLE = 0,
    INVALID_ACTION = 1,
    UNRESOLVED_EXECUTION_OUTCOME = 2,
    RETRY_SAFETY_NOT_ESTABLISHED = 3,
    RETRY_UNSAFE = 4,
    MAXIMUM_ATTEMPTS_REACHED = 5,
    NO_PRIOR_ATTEMPT = 6,
    INVALID_RECOVERY_CONTEXT = 7
};

class RecoveryDecision final
{
public:

    [[nodiscard]]
    RecoveryDecisionType decisionType() const noexcept
    {
        return decision_type_;
    }

    [[nodiscard]]
    RecoveryDecisionReason reason() const noexcept
    {
        return reason_;
    }

private:

    RecoveryDecision(RecoveryDecisionType decision_type, RecoveryDecisionReason reason) noexcept : decision_type_(decision_type), reason_(reason)
    {
    }

    RecoveryDecisionType decision_type_;
    RecoveryDecisionReason reason_;

    friend class RecoveryPolicy;
};

}

#endif
