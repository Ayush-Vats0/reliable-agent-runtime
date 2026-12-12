#include "runtime/operation/operation.hpp"  //operation.hpp declares the class whose member functions are implemented here
#include "runtime/operation/attempt_creation_authorization.hpp"
#include "runtime/operation/attempt_status_update_authorization.hpp"
#include <limits>
#include <utility>
#include <stdexcept>

namespace runtime
{
   //Constructor
   Operation::Operation(const OperationId& operation_id, const ActionIntent& original_action_intent, std::shared_ptr<const runtime::common::ValidatedAction>
      validated_action, std::shared_ptr<const runtime::common::ValidatedExpectedOutcome> validated_expected_outcome)
    : operation_id(operation_id), lifecycle_state(LifecycleState::IDLE), failure_kind(std::nullopt), failure_detail(std::nullopt),
      original_action_intent(original_action_intent), validated_action(std::move(validated_action)), validated_expected_outcome(std::move(validated_expected_outcome)),
      attempts()
{
    if (!original_action_intent.actionPayload())
    {
        throw std::invalid_argument("Operation requires an original action payload");
    }

    if (!original_action_intent.expectedOutcome())
    {
        throw std::invalid_argument("Operation requires an original expected outcome");
    }

    if (!this->validated_action)
    {
        throw std::invalid_argument("Operation requires a validated action");
    }

    if (!this->validated_expected_outcome)
    {
        throw std::invalid_argument("Operation requires a validated expected outcome");
    }
}

/*
  operation_id(operation_id) initializes the Operation's identity.

  lifecycle_state(LifecycleState::IDLE) establishes its initial lifecycle state.

  attempts() initializes an empty vector.
*/

bool Operation::isLifecycleTransitionPermitted(LifecycleState current_state, LifecycleState requested_state) const
{
    switch (current_state)
    {
        case LifecycleState::IDLE:
            return requested_state == LifecycleState::VALIDATING || requested_state == LifecycleState::FAILED;

        case LifecycleState::VALIDATING:
            return requested_state == LifecycleState::READY || requested_state == LifecycleState::FAILED;

        case LifecycleState::READY:
            return requested_state == LifecycleState::EXECUTING || requested_state == LifecycleState::FAILED;

        case LifecycleState::EXECUTING:
            return requested_state == LifecycleState::VERIFYING || requested_state == LifecycleState::RECOVERING || requested_state == LifecycleState::RECONCILING;

        case LifecycleState::VERIFYING:
            return requested_state == LifecycleState::COMPLETED || requested_state == LifecycleState::RECOVERING || requested_state == LifecycleState::RECONCILING ||
                   requested_state == LifecycleState::FAILED;

        case LifecycleState::RECONCILING:
            return requested_state == LifecycleState::VERIFYING || requested_state == LifecycleState::RECOVERING || requested_state == LifecycleState::RECONCILING ||
                   requested_state == LifecycleState::UNRESOLVED;

        case LifecycleState::RECOVERING:
            return requested_state == LifecycleState::READY || requested_state == LifecycleState::FAILED;

        case LifecycleState::UNRESOLVED:
            return requested_state == LifecycleState::VERIFYING || requested_state == LifecycleState::RECOVERING;

        case LifecycleState::COMPLETED:
        case LifecycleState::FAILED:
            return false;
    }

    return false;
}

    LifecycleTransitionResult Operation::tryTransitionLifecycleState(LifecycleAuthorization& authorization)
{
    // Step 1: Consume authorization.
    // Every submitted token is consumed, even if validation fails.
    if (!authorization.tryConsume())
    {
        return LifecycleTransitionResult::AUTHORIZATION_ALREADY_USED;
    }

    // Step 2: Verify Operation identity.
    if (authorization.getOperationId() != operation_id)
    {
        return LifecycleTransitionResult::OPERATION_MISMATCH;
    }

    // Step 3: Verify authorization freshness.
    if (authorization.getExpectedState() != lifecycle_state)
    {
        return LifecycleTransitionResult::STALE_AUTHORIZATION;
    }

    // Step 4: Validate the requested transition.
    if (!isLifecycleTransitionPermitted(lifecycle_state, authorization.getRequestedState()))
    {
        return LifecycleTransitionResult::INVALID_TRANSITION;
    }

    // Step 5: Validate failure context.
    const bool requests_failure = authorization.getRequestedState() == LifecycleState::FAILED;

    if (requests_failure)
    {
        if (!authorization.getFailureKind().has_value() || !authorization.getFailureDetail().has_value() || authorization.getFailureDetail()->empty())
        {
            return LifecycleTransitionResult::FAILURE_CONTEXT_REQUIRED;
        }

        const OperationFailureKind failure_kind = *authorization.getFailureKind();

        if (lifecycle_state == LifecycleState::IDLE)
        {
           if (failure_kind != OperationFailureKind::PRE_EXECUTION_COORDINATION_FAILURE)
           {
               return LifecycleTransitionResult::FAILURE_CONTEXT_INVALID_FOR_TRANSITION;
           }
        }
        else if (lifecycle_state == LifecycleState::VALIDATING)
        {
               const bool valid_failure_kind = failure_kind == OperationFailureKind::FINAL_CONSISTENCY_VALIDATION_FAILURE ||
               failure_kind == OperationFailureKind::PRE_EXECUTION_COORDINATION_FAILURE;

               if (!valid_failure_kind)
               {
                  return LifecycleTransitionResult::FAILURE_CONTEXT_INVALID_FOR_TRANSITION;
               }
        }
        else if (lifecycle_state == LifecycleState::READY)
        {
               const bool valid_failure_kind = failure_kind == OperationFailureKind::PRE_EXECUTION_EVENT_APPEND_FAILURE ||
               failure_kind == OperationFailureKind::PRE_EXECUTION_COORDINATION_FAILURE;

               if (!valid_failure_kind)
               {
                  return LifecycleTransitionResult::FAILURE_CONTEXT_INVALID_FOR_TRANSITION;
               }
        }

        else if (lifecycle_state == LifecycleState::RECOVERING)
        {
            if (failure_kind != OperationFailureKind::RECOVERY_NOT_PERMITTED)
            {
                return LifecycleTransitionResult::FAILURE_CONTEXT_INVALID_FOR_TRANSITION;
            }
        }

        else
        {
               return LifecycleTransitionResult::FAILURE_CONTEXT_INVALID_FOR_TRANSITION;
        }
     }

     else
     {
        if (authorization.getFailureKind().has_value() || authorization.getFailureDetail().has_value())
        {
               return LifecycleTransitionResult::FAILURE_CONTEXT_NOT_ALLOWED;
        }
     }

    // Step 6: Store failure context only after all
    // authorization and transition checks have passed.
    if (requests_failure)
    {
        failure_kind = authorization.getFailureKind();
        failure_detail = authorization.getFailureDetail();
    }

    // Step 7: Apply the authorized transition.
    lifecycle_state = authorization.getRequestedState();

    return LifecycleTransitionResult::TRANSITIONED;
}

    //Read Only Accessors
    const OperationId& Operation::getOperationId() const
    {
         return operation_id;
    }

    LifecycleState Operation::getLifecycleState() const
    {
         return lifecycle_state;
    }

    const std::optional<OperationFailureKind>& Operation::getFailureKind() const noexcept
    {
         return failure_kind;
    }

    const std::optional<std::string>& Operation::getFailureDetail() const noexcept
    {
         return failure_detail;
    }

    std::size_t Operation::getAttemptCount() const
    {
         return attempts.size();
    }

    const std::shared_ptr<const runtime::common::ValidatedAction>& Operation::getValidatedAction() const
    {
         return validated_action;
    }

    const std::shared_ptr<const runtime::common::ValidatedExpectedOutcome>& Operation::getValidatedExpectedOutcome() const
    {
         return validated_expected_outcome;
    }

    const ActionIntent& Operation::getOriginalActionIntent() const noexcept
    {
         return original_action_intent;
    }

/*
    Method	    |       Return type	     |                      Reason
getOperationId()    |	const OperationId&   |     Avoids copying and prevents modification through the returned reference
getLifecycleState() |	LifecycleState	     |     Small enum returned by value
getAttemptCount()   |	std::size_t	     |     Matches the container's size() return type

*/

    std::optional<ExecutionAttemptSnapshot> Operation::findAttempt(const AttemptId& attempt_id) const
    {
         for (const ExecutionAttempt& attempt : attempts)
         {
             if (attempt.getAttemptId() == attempt_id)
             {
                 return ExecutionAttemptSnapshot
                 {
                      attempt.getAttemptId(),
                      attempt.getOperationId(),
                      attempt.getAttemptNumber(),
                      attempt.getStatus(),
                      attempt.getVerificationOutcome()
                 };
             }
           }

           return std::nullopt;
     }

    OperationSnapshot Operation::createSnapshot() const
    {
           OperationSnapshot snapshot
           {
              operation_id,
              lifecycle_state,
              {},
              failure_kind,
              failure_detail
           };

           snapshot.attempts.reserve(attempts.size());

           for (const ExecutionAttempt& attempt : attempts)
           {
              snapshot.attempts.push_back(ExecutionAttemptSnapshot{attempt.getAttemptId(), attempt.getOperationId(), attempt.getAttemptNumber(),
              attempt.getStatus(), attempt.getVerificationOutcome()});
           }

           return snapshot;
    }

     AttemptCreationResult Operation::tryCreateAttempt(AttemptCreationAuthorization& authorization)
     {
          // Step 1: Consume authorization.
          if (!authorization.tryConsume())
          {
             return AttemptCreationResult::AUTHORIZATION_ALREADY_USED;
          }

          // Step 2: Verify Operation identity.
          if (authorization.getOperationId() != operation_id)
          {
             return AttemptCreationResult::OPERATION_MISMATCH;
          }

          // Step 3: Verify expected lifecycle state.
          if (authorization.getExpectedState() != lifecycle_state)
          {
             return AttemptCreationResult::STALE_AUTHORIZATION;
          }

          // Step 4: Verify lifecycle eligibility and Attempt-history consistency.
          //
          // Initial Attempt:
          //   VALIDATING with no existing Attempts.
          //
          // Retry Attempt:
          //   RECOVERING with at least one existing Attempt.
          //
          // Runtime-issued authorization must identify the exact state.

          const bool initial_attempt_eligible = lifecycle_state == LifecycleState::VALIDATING && attempts.empty();

          const bool retry_attempt_eligible = lifecycle_state == LifecycleState::RECOVERING && !attempts.empty();

          if (!initial_attempt_eligible && !retry_attempt_eligible)
          {
              return AttemptCreationResult::OPERATION_STATE_NOT_ELIGIBLE;
          }

          // Step 5: Verify expected attempt count.
          if (authorization.getExpectedAttemptCount() != attempts.size())
          {
             return AttemptCreationResult::STALE_AUTHORIZATION;
          }

          // Step 6: Reject duplicate AttemptId.
          const AttemptId& attempt_id = authorization.getAttemptId();

          for (const ExecutionAttempt& attempt : attempts)
          {
              if (attempt.getAttemptId() == attempt_id)
              {
                 return AttemptCreationResult::DUPLICATE_ATTEMPT_ID;
              }
          }

          // Step 7: Check attempt-number capacity.
          constexpr std::uint32_t max_attempt_number = std::numeric_limits<std::uint32_t>::max();

          if (attempts.size() >= static_cast<std::size_t>(max_attempt_number))
          {
             return AttemptCreationResult::ATTEMPT_NUMBER_EXHAUSTED;
          }

         // Step 8: Derive the next attempt number.
         const std::uint32_t next_attempt_number = static_cast<std::uint32_t>(attempts.size()) + 1U;

         // Step 9: Construct a temporary candidate.
         ExecutionAttempt candidate(attempt_id, operation_id, next_attempt_number);

         // Step 10: Move the candidate into Operation-owned storage.
         attempts.push_back(std::move(candidate));

         return AttemptCreationResult::CREATED;
     }

     AttemptUpdateResult Operation::tryUpdateAttemptStatus(AttemptStatusUpdateAuthorization& authorization)
     {
          // Step 1: Consume authorization.
          if (!authorization.tryConsume())
          {
             return AttemptUpdateResult::AUTHORIZATION_ALREADY_USED;
          }

          // Step 2: Verify Operation identity.
          if (authorization.getOperationId() != operation_id)
          {
             return AttemptUpdateResult::OPERATION_MISMATCH;
          }

          // Step 3: Locate the specified attempt.
          const AttemptId& attempt_id = authorization.getAttemptId();

          for (ExecutionAttempt& attempt : attempts)
          {
              if (attempt.getAttemptId() == attempt_id)
              {
                 // Step 4: Verify expected status.
                 if (attempt.getStatus() != authorization.getExpectedStatus())
                 {
                     return AttemptUpdateResult::STALE_AUTHORIZATION;
                 }

                 // Step 5: Enforce the attempt's local transition rules.
                 if (attempt.tryUpdateStatus(authorization.getRequestedStatus()))
                 {
                     return AttemptUpdateResult::UPDATED;
                 }

                 return AttemptUpdateResult::INVALID_TRANSITION;
              }
           }

          // Step 6: No matching attempt exists.
          return AttemptUpdateResult::ATTEMPT_NOT_FOUND;
      }

      VerificationOutcomeUpdateResult Operation::tryUpdateVerificationOutcome(VerificationStatusUpdateAuthorization& authorization)
      {
        // Step 1: Consume authorization.
        if (!authorization.tryConsume())
        {
            return VerificationOutcomeUpdateResult::AUTHORIZATION_ALREADY_USED;
        }

        // Step 2: Verify Operation identity.
        if (authorization.getOperationId() != operation_id)
        {
           return VerificationOutcomeUpdateResult::OPERATION_MISMATCH;
        }

       // Step 3: Locate the specified attempt.
       const AttemptId& attempt_id = authorization.getAttemptId();

       for (ExecutionAttempt& attempt : attempts)
       {
           if (attempt.getAttemptId() == attempt_id)
           {
            // Step 4: Verify the expected retained outcome
            // and apply the requested update.
            if (attempt.tryUpdateVerificationOutcome(authorization.getExpectedOutcome(), authorization.getRequestedOutcome()))
            {
                return VerificationOutcomeUpdateResult::UPDATED;
            }

            return VerificationOutcomeUpdateResult::STALE_AUTHORIZATION;
           }
        }

        // Step 5: No matching attempt exists.
        return VerificationOutcomeUpdateResult::ATTEMPT_NOT_FOUND;
     }

}
