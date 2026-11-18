
#ifndef ATTEMPT_UPDATE_RESULT_HPP
#define ATTEMPT_UPDATE_RESULT_HPP

namespace runtime
{

enum class AttemptUpdateResult
{
    UPDATED,
    AUTHORIZATION_ALREADY_USED,
    OPERATION_MISMATCH,
    ATTEMPT_NOT_FOUND,
    STALE_AUTHORIZATION,
    INVALID_TRANSITION
};

}

#endif

/*
Validation sequence:

Step	Validation	                                          Failure result
1	Consume authorization	                                  AUTHORIZATION_ALREADY_USED
2	Verify Operation ID	                                  OPERATION_MISMATCH
3	Locate the specified Attempt ID	                          ATTEMPT_NOT_FOUND
4	Compare current status with expected status	          STALE_AUTHORIZATION
5	Request the status transition from ExecutionAttempt	  INVALID_TRANSITION
6	Confirm successful update	                          UPDATED
*/
