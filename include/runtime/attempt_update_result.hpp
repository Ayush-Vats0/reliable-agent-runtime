#ifndef ATTEMPT_UPDATE_RESULT_HPP
#define ATTEMPT_UPDATE_RESULT_HPP

namespace runtime
{

enum class AttemptUpdateResult
{
    UPDATED,
    ATTEMPT_NOT_FOUND,
    INVALID_TRANSITION
};

}

#endif

//This allows the Runtime Controller to distinguish an absent attempt from a prohibited status transition.
