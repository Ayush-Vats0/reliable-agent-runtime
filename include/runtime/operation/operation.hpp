#ifndef OPERATION_HPP
#define OPERATION_HPP

#include <cstdint>
#include <optional>
#include <cstddef>
#include <vector>

#include "operation_id.hpp"
#include "lifecycle_state.hpp"
#include "execution_attempt.hpp"
#include "execution_attempt_snapshot.hpp"
#include "attempt_creation_result.hpp"
#include "attempt_update_result.hpp"
#include "lifecycle_authorization.hpp"
#include "lifecycle_transition_result.hpp"
#include "attempt_creation_authorization.hpp"
#include "attempt_status_update_authorization.hpp"
#include "operation_snapshot.hpp"

namespace runtime
{

class OperationFactory;

class RuntimeController;

class Operation
{
private:

    // Operation identity and lifecycle data
    OperationId operation_id;
    LifecycleState lifecycle_state;

    // Operation-owned execution attempt history
    std::vector<ExecutionAttempt> attempts;

    // Validates whether a lifecycle transition is permitted.
    bool isLifecycleTransitionPermitted(LifecycleState current_state, LifecycleState requested_state) const;

    // OperationFactory is the sole creator of Operation.
    explicit Operation(const OperationId& operation_id);

    friend class OperationFactory;

public:

    // Copy and move operations are prohibited.
    Operation(const Operation&) = delete;
    Operation& operator=(const Operation&) = delete;

    Operation(Operation&&) = delete;
    Operation& operator=(Operation&&) = delete;

    // Read-only accessors
    const OperationId& getOperationId() const;

    LifecycleState getLifecycleState() const;

    std::size_t getAttemptCount() const;

    // Detached attempt lookup
    std::optional<ExecutionAttemptSnapshot> findAttempt(const AttemptId& attempt_id) const;

    // Create a detached snapshot of the Operation and its attempts.
    OperationSnapshot createSnapshot() const;

    // Controlled attempt creation
    AttemptCreationResult tryCreateAttempt(AttemptCreationAuthorization& authorization);

    // Controlled attempt status update
    AttemptUpdateResult tryUpdateAttemptStatus(AttemptStatusUpdateAuthorization& authorization);

    LifecycleTransitionResult tryTransitionLifecycleState(LifecycleAuthorization& authorization);

};

}

#endif
