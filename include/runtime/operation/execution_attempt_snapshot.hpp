#ifndef EXECUTION_ATTEMPT_SNAPSHOT_HPP
#define EXECUTION_ATTEMPT_SNAPSHOT_HPP

#include <cstdint>
#include <optional>
#include "runtime/verification/verification_outcome.hpp"
#include "attempt_id.hpp"
#include "operation_id.hpp"
#include "execution_status.hpp"

namespace runtime
{

struct ExecutionAttemptSnapshot
{
    AttemptId attempt_id;
    OperationId operation_id;
    std::uint32_t attempt_number;
    ExecutionStatus status;
    std::optional<verification::VerificationOutcome> verification_outcome;
};

}

#endif

//Its an snapshot. A caller can modify its local copy. But those modifications cannot affect the actual attempt stored by Operation.
