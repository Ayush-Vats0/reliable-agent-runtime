#pragma once

#include <stdexcept>
#include <string>

namespace runtime::environment
{

class EnvironmentIntegrationConfigurationError final
    : public std::runtime_error
{
public:
    explicit EnvironmentIntegrationConfigurationError(const std::string& message) : std::runtime_error(message)
    {
    }
};

} // namespace runtime::environment

