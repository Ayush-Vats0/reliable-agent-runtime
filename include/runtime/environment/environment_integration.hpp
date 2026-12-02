#pragma once

#include <memory>

#include "runtime/environment/environment_validator.hpp"
#include "runtime/execution/environment_execution_port.hpp"
#include "runtime/verification/environment_verifier.hpp"

namespace runtime::warehouse
{

class WarehouseEnvironmentIntegrationFactory;

} // namespace runtime::warehouse

namespace runtime::environment
{

class EnvironmentIntegration final
{
public:
    EnvironmentIntegration(const EnvironmentIntegration&) = delete;
    EnvironmentIntegration& operator=(const EnvironmentIntegration&) = delete;

    EnvironmentIntegration(EnvironmentIntegration&&) = delete;
    EnvironmentIntegration& operator=(EnvironmentIntegration&&) = delete;

    [[nodiscard]]
    const EnvironmentValidator& validator() const noexcept;

    [[nodiscard]]
    runtime::execution::EnvironmentExecutionPort& executionPort() const noexcept;

    [[nodiscard]]
    const runtime::verification::EnvironmentVerifier& verifier() const noexcept;

private:
    friend class runtime::warehouse::WarehouseEnvironmentIntegrationFactory;

    EnvironmentIntegration(std::shared_ptr<void> environment_owner, std::shared_ptr<const EnvironmentValidator> validator,
        std::shared_ptr<runtime::execution::EnvironmentExecutionPort> execution_port, std::shared_ptr<const runtime::verification::EnvironmentVerifier> verifier);

    // Must be declared first: destroyed last.
    // Keeps objects borrowed by the capabilities alive.
    std::shared_ptr<void> environment_owner_;

    std::shared_ptr<const EnvironmentValidator> validator_;
    std::shared_ptr<runtime::execution::EnvironmentExecutionPort> execution_port_;
    std::shared_ptr<const runtime::verification::EnvironmentVerifier> verifier_;
};

} // namespace runtime::environment
