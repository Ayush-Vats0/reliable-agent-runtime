#ifndef OPERATION_HPP
#define OPERATION_HPP

#include <cstdint>
#include <optional>
#include <cstddef>
#include <vector>
#include <memory>
#include <string>

#include "operation_failure_kind.hpp"
#include "runtime/common/validated_action.hpp"
#include "runtime/common/validated_expected_outcome.hpp"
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
#include "runtime/common/action_intent.hpp"
#include "verification_outcome_update_result.hpp"
#include "verification_status_update_authorization.hpp"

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

    std::optional<OperationFailureKind> failure_kind;
    std::optional<std::string> failure_detail;

    // Operation-owned immutable request.
    ActionIntent original_action_intent;

    // Operation-owned validated request
    std::shared_ptr<const runtime::common::ValidatedAction> validated_action;

    std::shared_ptr<const runtime::common::ValidatedExpectedOutcome> validated_expected_outcome;

    // Operation-owned execution attempt history
    std::vector<ExecutionAttempt> attempts;

    // Validates whether a lifecycle transition is permitted.
    bool isLifecycleTransitionPermitted(LifecycleState current_state, LifecycleState requested_state) const;

    // OperationFactory is the sole creator of Operation.
    explicit Operation(const OperationId& operation_id, const ActionIntent& original_action_intent,
    std::shared_ptr<const runtime::common::ValidatedAction> validated_action,
    std::shared_ptr<const runtime::common::ValidatedExpectedOutcome> validated_expected_outcome);

    friend class OperationFactory;

public:

    // Copy and move operations are prohibited.
    Operation(const Operation&) = delete;
    Operation& operator=(const Operation&) = delete;

    Operation(Operation&&) = delete;
    Operation& operator=(Operation&&) = delete;

    // Read-only accessors
    [[nodiscard]]
    const ActionIntent& getOriginalActionIntent() const noexcept;

    const OperationId& getOperationId() const;

    LifecycleState getLifecycleState() const;

    std::size_t getAttemptCount() const;

    const std::optional<OperationFailureKind>& getFailureKind() const noexcept;

    const std::optional<std::string>& getFailureDetail() const noexcept;

    // Read-only access to the Operation's validated request
    const std::shared_ptr<const runtime::common::ValidatedAction>& getValidatedAction() const;

    const std::shared_ptr<const runtime::common::ValidatedExpectedOutcome>& getValidatedExpectedOutcome() const;

    // Detached attempt lookup
    std::optional<ExecutionAttemptSnapshot> findAttempt(const AttemptId& attempt_id) const;

    // Create a detached snapshot of the Operation and its attempts.
    OperationSnapshot createSnapshot() const;

    // Controlled attempt creation
    AttemptCreationResult tryCreateAttempt(AttemptCreationAuthorization& authorization);

    // Controlled attempt status update
    AttemptUpdateResult tryUpdateAttemptStatus(AttemptStatusUpdateAuthorization& authorization);

    // Controlled verification-outcome update
    VerificationOutcomeUpdateResult tryUpdateVerificationOutcome(VerificationStatusUpdateAuthorization& authorization);

    LifecycleTransitionResult tryTransitionLifecycleState(LifecycleAuthorization& authorization);

};

}

#endif
