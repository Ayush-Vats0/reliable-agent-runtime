#pragma once

#include "runtime/verification/environment_verifier.hpp"

namespace runtime::warehouse
{

class WarehouseEnvironmentVerifier final : public runtime::verification::EnvironmentVerifier
{
public:
    WarehouseEnvironmentVerifier() noexcept = default;

    WarehouseEnvironmentVerifier(const WarehouseEnvironmentVerifier&) = delete;

    WarehouseEnvironmentVerifier(WarehouseEnvironmentVerifier&&) = delete;

    WarehouseEnvironmentVerifier& operator=(const WarehouseEnvironmentVerifier&) = delete;

    WarehouseEnvironmentVerifier& operator=(WarehouseEnvironmentVerifier&&) = delete;

    [[nodiscard]]
    runtime::verification::VerificationResult verify(const runtime::OperationId& operation_id, const runtime::AttemptId& attempt_id,
    const runtime::common::ValidatedExpectedOutcome& expected_outcome, const std::shared_ptr<const runtime::execution::ExecutionEvidence>& evidence) const override;
};

} // namespace runtime::warehouse
