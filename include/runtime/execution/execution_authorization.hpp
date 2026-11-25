#ifndef EXECUTION_AUTHORIZATION_HPP
#define EXECUTION_AUTHORIZATION_HPP

#include "runtime/operation/operation_id.hpp"
#include "runtime/operation/attempt_id.hpp"

namespace runtime
{

class RuntimeController;

class ExecutionAuthorization
{
private:

    // Immutable authorization data.
    const OperationId operation_id;
    const AttemptId attempt_id;

    // Only RuntimeController can issue execution authorization.
    ExecutionAuthorization(const OperationId& operation_id, const AttemptId& attempt_id);

    friend class RuntimeController;

    // One-time-use protection.
    bool consumed;

public:

    // Authorization tokens cannot be copied or moved.
    ExecutionAuthorization(const ExecutionAuthorization&) = delete;

    ExecutionAuthorization& operator=(const ExecutionAuthorization&) = delete;

    ExecutionAuthorization(ExecutionAuthorization&&) = delete;

    ExecutionAuthorization& operator=(ExecutionAuthorization&&) = delete;

    // Read-only authorization data.
    const OperationId& getOperationId() const;

    const AttemptId& getAttemptId() const;

    // Consumes the authorization exactly once.
    bool tryConsume();

};

}

#endif
