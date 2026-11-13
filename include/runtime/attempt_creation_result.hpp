#ifndef ATTEMPT_CREATION_RESULT_HPP
#define ATTEMPT_CREATION_RESULT_HPP

namespace runtime
{

enum class AttemptCreationResult
{
    CREATED,
    OPERATION_NOT_READY,
    DUPLICATE_ATTEMPT_ID,
    ATTEMPT_NUMBER_EXHAUSTED
};

}

#endif

/*

REATED: attempt successfully constructed and stored.



OPERATION_NOT_READY: lifecycle state isn't READY.



DUPLICATE_ATTEMPT_ID: identifier already exists within this Operation.



ATTEMPT_NUMBER_EXHAUSTED: no representable next attempt number remains.



Exceptional failures, such as allocation failure, propagate as exceptions.

*/
