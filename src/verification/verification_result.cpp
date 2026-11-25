#include "runtime/verification/verification_result.hpp"

#include <utility>

namespace runtime::verification
{

VerificationResult::VerificationResult(runtime::OperationId operation_id, runtime::AttemptId attempt_id, VerificationOutcome outcome)
    : operation_id_(std::move(operation_id)), attempt_id_(std::move(attempt_id)), outcome_(outcome)
{
}

const runtime::OperationId& VerificationResult::operationId() const noexcept
{
    return operation_id_;
}

const runtime::AttemptId& VerificationResult::attemptId() const noexcept
{
    return attempt_id_;
}

VerificationOutcome VerificationResult::outcome() const noexcept
{
    return outcome_;
}

} // namespace runtime::verification

