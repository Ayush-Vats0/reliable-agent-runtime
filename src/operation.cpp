#include "runtime/operation.hpp"  //operation.hpp declares the class whose member functions are implemented here
#include <limits>
#include <utility>

namespace runtime
{
   //Constructor
   Operation::Operation(const OperationId& operation_id) : operation_id(operation_id), lifecycle_state(LifecycleState::IDLE), attempts()
   {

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
                      return requested_state == LifecycleState::VALIDATING;

                 case LifecycleState::VALIDATING:
                      return requested_state == LifecycleState::READY || requested_state == LifecycleState::FAILED;

                 case LifecycleState::READY:
                      return requested_state == LifecycleState::EXECUTING;

                 case LifecycleState::EXECUTING:
                      return requested_state == LifecycleState::VERIFYING || requested_state == LifecycleState::RECONCILING;

                 case LifecycleState::VERIFYING:
                      return requested_state == LifecycleState::COMPLETED || requested_state == LifecycleState::RECOVERING || requested_state == LifecycleState::FAILED;

                 case LifecycleState::RECONCILING:
                      return requested_state == LifecycleState::COMPLETED ||
                             requested_state == LifecycleState::RECOVERING ||
                             requested_state == LifecycleState::UNRESOLVED;

                 case LifecycleState::RECOVERING:
                      return requested_state == LifecycleState::READY || requested_state == LifecycleState::FAILED;

                 case LifecycleState::UNRESOLVED:
                      return requested_state == LifecycleState::VERIFYING;

                 case LifecycleState::COMPLETED:
                 case LifecycleState::FAILED:
                      return false;
         }

          return false;
     }

    LifecycleTransitionResult Operation::tryTransitionLifecycleState(LifecycleAuthorization& authorization)
    {

       // Step 1: Reject previously consumed authorization.
       if (authorization.consumed)
       {
          return LifecycleTransitionResult::AUTHORIZATION_ALREADY_USED;
       }

       // Step 2: Consume authorization before processing it.
       authorization.consumed = true;

       // Step 3: Verify Operation identity.
       if (authorization.operation_id != operation_id)
       {
           return LifecycleTransitionResult::OPERATION_MISMATCH;
       }

       // Step 4: Verify authorization freshness.
       if (authorization.expected_state != lifecycle_state)
       {
           return LifecycleTransitionResult::STALE_AUTHORIZATION;
       }

       // Step 5: Validate the requested transition.
       if (!isLifecycleTransitionPermitted(lifecycle_state, authorization.requested_state))
       {
           return LifecycleTransitionResult::INVALID_TRANSITION;
       }

       // Step 6: Apply the authorized transition.
       lifecycle_state = authorization.requested_state;

       // Step 7: Report success.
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

    std::size_t Operation::getAttemptCount() const
    {
         return attempts.size();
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
                      attempt.getStatus()
                 };
             }
           }

           return std::nullopt;
     }

     AttemptCreationResult Operation::tryCreateAttempt(const AttemptId& attempt_id)
     {
           // Step 1: Check lifecycle eligibility.
           if (lifecycle_state != LifecycleState::READY)
           {
              return AttemptCreationResult::OPERATION_NOT_READY;
           }

           // Step 2: Reject duplicate AttemptId within this Operation.
           for (const ExecutionAttempt& attempt : attempts)
           {
               if (attempt.getAttemptId() == attempt_id)
               {
                  return AttemptCreationResult::DUPLICATE_ATTEMPT_ID;
               }
           }

          // Step 3: Check whether another attempt number is available.
          constexpr std::uint32_t max_attempt_number = std::numeric_limits<std::uint32_t>::max();

          if (attempts.size() >= static_cast<std::size_t>(max_attempt_number))
          {
                return AttemptCreationResult::ATTEMPT_NUMBER_EXHAUSTED;
          }

         // Step 4: Derive the next attempt number.
         const std::uint32_t next_attempt_number = static_cast<std::uint32_t>(attempts.size()) + 1U;

         // Step 5: Construct a temporary candidate.
         ExecutionAttempt candidate(attempt_id, operation_id, next_attempt_number);

         // Step 6: Move the candidate into Operation-owned storage.
         attempts.push_back(std::move(candidate));

         // Step 7: Report success only after insertion succeeds.
         return AttemptCreationResult::CREATED;
     }

     AttemptUpdateResult Operation::tryUpdateAttemptStatus(const AttemptId& attempt_id, ExecutionStatus new_status)
     {
        // Step 1: Locate the requested attempt.
        for (ExecutionAttempt& attempt : attempts)
        {
            if (attempt.getAttemptId() == attempt_id)
            {
               // Step 2: Request the status update.
               if (attempt.tryUpdateStatus(new_status))
               {
                   return AttemptUpdateResult::UPDATED;
               }

               // Step 3: The attempt exists, but the transition is invalid.
               return AttemptUpdateResult::INVALID_TRANSITION;
            }
        }

        // Step 4: No matching attempt exists.
        return AttemptUpdateResult::ATTEMPT_NOT_FOUND;
     }

}
