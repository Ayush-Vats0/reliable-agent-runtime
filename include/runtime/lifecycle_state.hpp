#ifndef LIFECYCLE_STATE_HPP
#define LIFECYCLE_STATE_HPP

namespace runtime
{

enum class LifecycleState
{
    IDLE,
    VALIDATING,
    READY,
    EXECUTING,
    VERIFYING,
    RECONCILING,
    RECOVERING,
    COMPLETED,
    FAILED,
    UNRESOLVED
};

}

#endif

//Represents the lifecycle state of a logical operation.
