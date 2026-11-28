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
    OPERATION_NOT_VALIDATING,
    DUPLICATE_ATTEMPT_ID,
    ATTEMPT_NUMBER_EXHAUSTED
};

}

#endif

/*
Operation performs the following checks, in this exact order:

Step	Validation	                                                 Failure result
1	Consume authorization	                                        AUTHORIZATION_ALREADY_USED
2	Verify Operation ID	                                        OPERATION_MISMATCH
3	Compare expected lifecycle state with current lifecycle state	STALE_AUTHORIZATION
4	Verify current lifecycle state is VALIDATING	                OPERATION_NOT_VALIDATING
5	Compare expected attempt count with actual attempt count	STALE_AUTHORIZATION
6	Check whether Attempt ID already exists	                        DUPLICATE_ATTEMPT_ID
7	Check attempt-number capacity	                                ATTEMPT_NUMBER_EXHAUSTED
8	Construct and store the new attempt	                        CREATED
*/
