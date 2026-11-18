#ifndef EXECUTION_ATTEMPT_HPP
#define EXECUTION_ATTEMPT_HPP

#include <cstdint>

#include "attempt_id.hpp"
#include "operation_id.hpp"
#include "execution_status.hpp"

namespace runtime
{

class Operation;

class ExecutionAttempt
{
private:

    // Immutable identity and association
    AttemptId attempt_id;
    OperationId operation_id;
    std::uint32_t attempt_number;

    // Mutable execution state
    ExecutionStatus status;

    // Private constructor: Operation creates attempts
    ExecutionAttempt(const AttemptId& attempt_id, const OperationId& operation_id, std::uint32_t attempt_number);

    // Operation controls status updates
    bool tryUpdateStatus(ExecutionStatus new_status);

    // Operation owns and controls attempt creation
    friend class Operation;

public:

    // Non-copyable
    ExecutionAttempt(const ExecutionAttempt&) = delete;
    ExecutionAttempt& operator=(const ExecutionAttempt&) = delete;

    // Move-constructible, not move-assignable
    ExecutionAttempt(ExecutionAttempt&& other) noexcept = default; //vector reallocation to move existing attempts without throwing
    ExecutionAttempt& operator=(ExecutionAttempt&&) = delete;

    // Read-only accessors
    const AttemptId& getAttemptId() const;
    const OperationId& getOperationId() const;
    std::uint32_t getAttemptNumber() const;
    ExecutionStatus getStatus() const;
};

}

#endif
