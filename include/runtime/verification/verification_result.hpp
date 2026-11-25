#pragma once

#include "runtime/operation/attempt_id.hpp"
#include "runtime/operation/operation_id.hpp"
#include "runtime/verification/verification_outcome.hpp"

namespace runtime::verification
{

class VerificationResult final
{
public:
    VerificationResult(runtime::OperationId operation_id, runtime::AttemptId attempt_id, VerificationOutcome outcome);

    VerificationResult(const VerificationResult&) = default;
    VerificationResult(VerificationResult&&) = default;

    VerificationResult& operator=(const VerificationResult&) = delete;
    VerificationResult& operator=(VerificationResult&&) = delete;

    [[nodiscard]]
    const runtime::OperationId& operationId() const noexcept;

    [[nodiscard]]
    const runtime::AttemptId& attemptId() const noexcept;

    [[nodiscard]]
    VerificationOutcome outcome() const noexcept;

private:
    const runtime::OperationId operation_id_;
    const runtime::AttemptId attempt_id_;
    const VerificationOutcome outcome_;
};

} // namespace runtime::verification
