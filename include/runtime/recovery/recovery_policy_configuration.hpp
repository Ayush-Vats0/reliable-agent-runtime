#ifndef RUNTIME_RECOVERY_POLICY_CONFIGURATION_HPP
#define RUNTIME_RECOVERY_POLICY_CONFIGURATION_HPP

#include <cstdint>

namespace runtime::recovery
{

class RecoveryPolicyConfiguration final
{
public:

    explicit RecoveryPolicyConfiguration(std::uint32_t maximum_attempts) noexcept : maximum_attempts_(maximum_attempts)
    {
    }

    [[nodiscard]]
    std::uint32_t maximumAttempts() const noexcept
    {
        return maximum_attempts_;
    }

private:

    std::uint32_t maximum_attempts_;
};

}

#endif
