#ifndef VERIFICATION_STATUS_UPDATE_AUTHORIZATION_HPP
#define VERIFICATION_STATUS_UPDATE_AUTHORIZATION_HPP

#include <optional>

#include "operation_id.hpp"
#include "attempt_id.hpp"
#include "runtime/verification/verification_outcome.hpp"

namespace runtime
{

class RuntimeController;

class VerificationStatusUpdateAuthorization
{
private:

    // Immutable authorization data.
    const OperationId operation_id;
    const AttemptId attempt_id;
    const std::optional<verification::VerificationOutcome> expected_outcome;
    const verification::VerificationOutcome requested_outcome;

    // Only RuntimeController can issue authorization.
    VerificationStatusUpdateAuthorization(const OperationId& operation_id, const AttemptId& attempt_id,
        const std::optional<verification::VerificationOutcome>& expected_outcome,
        verification::VerificationOutcome requested_outcome);

    friend class RuntimeController;

    // One-time-use protection.
    bool consumed;

public:

    // Authorization tokens cannot be copied or moved.
    VerificationStatusUpdateAuthorization(const VerificationStatusUpdateAuthorization&) = delete;
    VerificationStatusUpdateAuthorization& operator=(const VerificationStatusUpdateAuthorization&) = delete;

    VerificationStatusUpdateAuthorization(VerificationStatusUpdateAuthorization&&) = delete;
    VerificationStatusUpdateAuthorization& operator=(VerificationStatusUpdateAuthorization&&) = delete;

    // Read-only authorization data.
    const OperationId& getOperationId() const;
    const AttemptId& getAttemptId() const;

    const std::optional<verification::VerificationOutcome>& getExpectedOutcome() const;
    verification::VerificationOutcome getRequestedOutcome() const;

    // Consumes the authorization exactly once.
    bool tryConsume();

};

}

#endif
