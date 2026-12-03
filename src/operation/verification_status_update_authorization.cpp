#include "runtime/operation/verification_status_update_authorization.hpp"

namespace runtime
{

VerificationStatusUpdateAuthorization::VerificationStatusUpdateAuthorization(const OperationId& operation_id, const AttemptId& attempt_id,
    const std::optional<verification::VerificationOutcome>& expected_outcome, verification::VerificationOutcome requested_outcome)
    : operation_id(operation_id), attempt_id(attempt_id), expected_outcome(expected_outcome), requested_outcome(requested_outcome), consumed(false)
{
}

const OperationId& VerificationStatusUpdateAuthorization::getOperationId() const
{
    return operation_id;
}

const AttemptId& VerificationStatusUpdateAuthorization::getAttemptId() const
{
    return attempt_id;
}

const std::optional<verification::VerificationOutcome>& VerificationStatusUpdateAuthorization::getExpectedOutcome() const
{
    return expected_outcome;
}

verification::VerificationOutcome VerificationStatusUpdateAuthorization::getRequestedOutcome() const
{
    return requested_outcome;
}

bool VerificationStatusUpdateAuthorization::tryConsume()
{
    if (consumed)
    {
        return false;
    }

    consumed = true;
    return true;
}

}
