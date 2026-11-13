#ifndef LIFECYCLE_AUTHORIZATION_HPP
#define LIFECYCLE_AUTHORIZATION_HPP

#include "operation_id.hpp"
#include "lifecycle_state.hpp"

namespace runtime
{

class RuntimeController;
class Operation;

class LifecycleAuthorization
{
private:

    // Authorization is bound to one Operation and one exact transition.
    OperationId operation_id;
    LifecycleState expected_state;
    LifecycleState requested_state;

    // Only RuntimeController can create authorization tokens.
    LifecycleAuthorization(const OperationId& operation_id, LifecycleState expected_state, LifecycleState requested_state);

    // Controlled access to authorization data.
    friend class RuntimeController;
    friend class Operation;

    // Prevents authorization reuse.
    bool consumed;

public:

    // Authorization tokens cannot be copied or moved.
    LifecycleAuthorization(const LifecycleAuthorization&) = delete;
    LifecycleAuthorization& operator=(const LifecycleAuthorization&) = delete;

    LifecycleAuthorization(LifecycleAuthorization&&) = delete;
    LifecycleAuthorization& operator=(LifecycleAuthorization&&) = delete;

};

}

#endif
