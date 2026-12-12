#ifndef ATTEMPT_CREATION_RESULT_HPP
#define ATTEMPT_CREATION_RESULT_HPP

namespace runtime
{

enum class AttemptCreationResult
{
    CREATED,
    AUTHORIZATION_ALREADY_USED,
    OPERATION_MISMATCH,
    STALE_AUTHORIZATION,
    OPERATION_STATE_NOT_ELIGIBLE,
    DUPLICATE_ATTEMPT_ID,
    ATTEMPT_NUMBER_EXHAUSTED
};

}

#endif

/*
Operation performs the following checks, in this exact order:

Step	Validation	                                Failure result
1	Consume authorization	                        AUTHORIZATION_ALREADY_USED
2	Verify Operation ID	                        OPERATION_MISMATCH
3	Compare expected lifecycle state	        STALE_AUTHORIZATION
4	Validate lifecycle and Attempt-history pairing	OPERATION_STATE_NOT_ELIGIBLE
5	Compare expected Attempt count	                STALE_AUTHORIZATION
6	Reject duplicate Attempt ID	                DUPLICATE_ATTEMPT_ID
7	Check Attempt-number capacity	                ATTEMPT_NUMBER_EXHAUSTED
8	Construct and store Attempt	                CREATED

*/
