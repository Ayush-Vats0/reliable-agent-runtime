#include "runtime/operation/execution_attempt.hpp"

#include <stdexcept>

namespace runtime
{

ExecutionAttempt::ExecutionAttempt(const AttemptId& attempt_id, const OperationId& operation_id, std::uint32_t attempt_number)
: attempt_id(attempt_id), operation_id(operation_id), attempt_number(attempt_number), status(ExecutionStatus::NOT_STARTED)
{
    if (attempt_number == 0)
    {
        throw std::invalid_argument("ExecutionAttempt number must start from 1");
    }
}

const AttemptId& ExecutionAttempt::getAttemptId() const
{
    return attempt_id;
}

const OperationId& ExecutionAttempt::getOperationId() const
{
    return operation_id;
}

std::uint32_t ExecutionAttempt::getAttemptNumber() const
{
    return attempt_number;
}

ExecutionStatus ExecutionAttempt::getStatus() const
{
    return status;
}

bool ExecutionAttempt::tryUpdateStatus(ExecutionStatus new_status)
{
    switch (status)
    {
        case ExecutionStatus::NOT_STARTED:
            if (new_status == ExecutionStatus::PENDING)
            {
                status = new_status;
                return true;
            }
            break;

        case ExecutionStatus::PENDING:
            if (new_status == ExecutionStatus::SUCCEEDED || new_status == ExecutionStatus::FAILED || new_status == ExecutionStatus::UNKNOWN)
            {
                status = new_status;
                return true;
            }
            break;

        case ExecutionStatus::UNKNOWN:
            if (new_status == ExecutionStatus::SUCCEEDED || new_status == ExecutionStatus::FAILED)
            {
                status = new_status;
                return true;
            }
            break;

        case ExecutionStatus::SUCCEEDED:
        case ExecutionStatus::FAILED:
            break;
    }

    return false;
}

}
