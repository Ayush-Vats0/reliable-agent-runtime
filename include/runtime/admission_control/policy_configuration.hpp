
#ifndef RUNTIME_POLICY_CONFIGURATION_HPP
#define RUNTIME_POLICY_CONFIGURATION_HPP

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace runtime
{

struct PolicyConfigurationEntry
{
    std::string policy_id;

    std::string policy_type;

    std::map<std::string, std::string> parameters;
};

class PolicyConfiguration final
{
public:
    explicit PolicyConfiguration(std::vector<PolicyConfigurationEntry> entries) : entries_(std::move(entries))
    {
    }

    [[nodiscard]]
    const std::vector<PolicyConfigurationEntry>& entries() const noexcept
    {
        return entries_;
    }

private:
    std::vector<PolicyConfigurationEntry> entries_;
};

} // namespace runtime

#endif // RUNTIME_POLICY_CONFIGURATION_HPP
