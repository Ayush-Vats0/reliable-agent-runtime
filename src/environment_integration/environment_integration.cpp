#include "runtime/environment/environment_integration.hpp"

#include <utility>

#include "runtime/environment/environment_integration_configuration_error.hpp"

namespace runtime::environment
{

EnvironmentIntegration::EnvironmentIntegration(std::shared_ptr<void> environment_owner, std::shared_ptr<const EnvironmentValidator> validator,
    std::shared_ptr<runtime::execution::EnvironmentExecutionPort> execution_port, std::shared_ptr<const runtime::verification::EnvironmentVerifier> verifier)
    : environment_owner_(std::move(environment_owner)), validator_(std::move(validator)), execution_port_(std::move(execution_port)), verifier_(std::move(verifier))
{
    if (!environment_owner_)
    {
        throw EnvironmentIntegrationConfigurationError("Environment integration owner is missing.");
    }

    if (!validator_)
    {
        throw EnvironmentIntegrationConfigurationError("Environment validator capability is missing.");
    }

    if (!execution_port_)
    {
        throw EnvironmentIntegrationConfigurationError("Environment execution port capability is missing.");
    }

    if (!verifier_)
    {
        throw EnvironmentIntegrationConfigurationError("Environment verifier capability is missing.");
    }
}

const EnvironmentValidator& EnvironmentIntegration::validator() const noexcept
{
    return *validator_;
}

runtime::execution::EnvironmentExecutionPort& EnvironmentIntegration::executionPort() const noexcept
{
    return *execution_port_;
}

const runtime::verification::EnvironmentVerifier& EnvironmentIntegration::verifier() const noexcept
{
    return *verifier_;
}

} // namespace runtime::environment
