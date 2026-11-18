#ifndef ATTEMPT_CREATION_AUTHORIZATION_HPP
#define ATTEMPT_CREATION_AUTHORIZATION_HPP

#include <cstddef>

#include "operation_id.hpp"
#include "attempt_id.hpp"
#include "lifecycle_state.hpp"

namespace runtime
{

class RuntimeController;

class AttemptCreationAuthorization
{
private:

    // Immutable authorization data.
    const OperationId operation_id;
    const AttemptId attempt_id;
    const LifecycleState expected_state;
    const std::size_t expected_attempt_count;

    // Only RuntimeController can issue authorization.
    AttemptCreationAuthorization(const OperationId& operation_id, const AttemptId& attempt_id, LifecycleState expected_state, std::size_t expected_attempt_count);

    friend class RuntimeController;

    // One-time-use protection.
    bool consumed;

public:

    // Authorization tokens cannot be copied or moved.
    AttemptCreationAuthorization(const AttemptCreationAuthorization&) = delete;

    AttemptCreationAuthorization& operator=(const AttemptCreationAuthorization&) = delete;

    AttemptCreationAuthorization(AttemptCreationAuthorization&&) = delete;

    AttemptCreationAuthorization& operator=(AttemptCreationAuthorization&&) = delete;

    // Read-only authorization data.
    const OperationId& getOperationId() const;
    const AttemptId& getAttemptId() const;
    LifecycleState getExpectedState() const;
    std::size_t getExpectedAttemptCount() const;

    // Consumes the authorization exactly once.
    bool tryConsume();

};

}

#endif
