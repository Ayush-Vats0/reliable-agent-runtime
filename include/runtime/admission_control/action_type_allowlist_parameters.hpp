#ifndef RUNTIME_ACTION_TYPE_ALLOWLIST_PARAMETERS_HPP
#define RUNTIME_ACTION_TYPE_ALLOWLIST_PARAMETERS_HPP

#include <set>
#include <string>
#include <vector>

namespace runtime
{

enum class ActionTypeAllowlistParseStatus
{
    VALID,
    EMPTY_PARAMETER,
    EMPTY_TOKEN,
    INVALID_IDENTIFIER,
    DUPLICATE_IDENTIFIER
};

struct ActionTypeAllowlistParseResult final
{
    ActionTypeAllowlistParseStatus status{ActionTypeAllowlistParseStatus::EMPTY_PARAMETER};

    std::set<std::string> action_type_ids{};

    std::vector<ActionTypeAllowlistParseStatus> issues{};
};

class ActionTypeAllowlistParameters final
{
public:
    [[nodiscard]]
    static ActionTypeAllowlistParseResult parse(const std::string& parameter_value);
};

} // namespace runtime

#endif // RUNTIME_ACTION_TYPE_ALLOWLIST_PARAMETERS_HPP
