#pragma once

#include "runtime/operation/attempt_id.hpp"
#include "runtime/operation/operation_id.hpp"
#include "runtime/common/validated_expected_outcome.hpp"
#include "runtime/verification/verification_result.hpp"

namespace runtime::verification
{

class EnvironmentVerifier
{
public:
    virtual ~EnvironmentVerifier() = default;

    [[nodiscard]]
    virtual VerificationResult verify(const runtime::OperationId& operation_id, const runtime::AttemptId& attempt_id, const runtime::common::ValidatedExpectedOutcome&
            expected_outcome) const = 0;
};

} // namespace runtime::verification

