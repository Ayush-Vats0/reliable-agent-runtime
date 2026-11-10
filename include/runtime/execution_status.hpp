#ifndef EXECUTION_STATUS_HPP
#define EXECUTION_STATUS_HPP

namespace runtime
{

enum class ExecutionStatus
{
    NOT_STARTED,
    PENDING,
    SUCCEEDED,
    FAILED,
    UNKNOWN
};

}

#endif

// Represents the execution status of an individual attempt.
