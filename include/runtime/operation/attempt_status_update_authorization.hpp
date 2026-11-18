#ifndef ATTEMPT_STATUS_UPDATE_AUTHORIZATION_HPP
#define ATTEMPT_STATUS_UPDATE_AUTHORIZATION_HPP

#include "operation_id.hpp"
#include "attempt_id.hpp"
#include "execution_status.hpp"

namespace runtime
{

class RuntimeController;

class AttemptStatusUpdateAuthorization
{
private:

    // Immutable authorization data.
    const OperationId operation_id;
    const AttemptId attempt_id;
    const ExecutionStatus expected_status;
    const ExecutionStatus requested_status;

    // Only RuntimeController can issue authorization.
    AttemptStatusUpdateAuthorization(const OperationId& operation_id, const AttemptId& attempt_id, ExecutionStatus expected_status, ExecutionStatus requested_status);

    friend class RuntimeController;

    // One-time-use protection.
    bool consumed;

public:

    // Authorization tokens cannot be copied or moved.
    AttemptStatusUpdateAuthorization(const AttemptStatusUpdateAuthorization&) = delete;

    AttemptStatusUpdateAuthorization& operator=(const AttemptStatusUpdateAuthorization&) = delete;

    AttemptStatusUpdateAuthorization(AttemptStatusUpdateAuthorization&&) = delete;

    AttemptStatusUpdateAuthorization& operator=(AttemptStatusUpdateAuthorization&&) = delete;

    // Read-only authorization data.
    const OperationId& getOperationId() const;
    const AttemptId& getAttemptId() const;
    ExecutionStatus getExpectedStatus() const;
    ExecutionStatus getRequestedStatus() const;

    // Consumes the authorization exactly once.
    bool tryConsume();

};

}
#endif

