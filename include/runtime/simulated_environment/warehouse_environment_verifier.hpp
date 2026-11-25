
#pragma once

#include "runtime/simulated_environment/warehouse_simulator.hpp"
#include "runtime/verification/environment_verifier.hpp"

namespace runtime::warehouse
{

class WarehouseEnvironmentVerifier final : public runtime::verification::EnvironmentVerifier
{
public:
    explicit WarehouseEnvironmentVerifier(const WarehouseSimulator& simulator) noexcept;

    WarehouseEnvironmentVerifier(const WarehouseEnvironmentVerifier&) = delete;

    WarehouseEnvironmentVerifier(WarehouseEnvironmentVerifier&&) = delete;

    WarehouseEnvironmentVerifier& operator=(const WarehouseEnvironmentVerifier&) = delete;

    WarehouseEnvironmentVerifier& operator=(WarehouseEnvironmentVerifier&&) = delete;

    [[nodiscard]]
    runtime::verification::VerificationResult verify(const runtime::OperationId& operation_id, const runtime::AttemptId& attempt_id,
        const runtime::common::ValidatedExpectedOutcome& expected_outcome) const override;

private:
    const WarehouseSimulator& simulator_;
};

} // namespace runtime::warehouse

