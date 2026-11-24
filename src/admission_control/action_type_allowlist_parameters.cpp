#include "runtime/admission_control/action_type_allowlist_parameters.hpp"

#include <cctype>
#include <set>
#include <utility>
#include <string>

namespace runtime
{
namespace
{

bool containsNonWhitespace(const std::string& value)
{
    for (const char character : value)
    {
        if (!std::isspace(static_cast<unsigned char>(character)))
        {
            return true;
        }
    }

    return false;
}

bool containsWhitespace(const std::string& value)
{
    for (const char character : value)
    {
        if (std::isspace(static_cast<unsigned char>(character)))
        {
            return true;
        }
    }

    return false;
}

} // namespace

ActionTypeAllowlistParseResult ActionTypeAllowlistParameters::parse(const std::string& parameter_value)
{
    ActionTypeAllowlistParseResult result{};

    if (!containsNonWhitespace(parameter_value))
    {
        result.status = ActionTypeAllowlistParseStatus::EMPTY_PARAMETER;

        result.issues.push_back(result.status);

        return result;
    }

    std::set<std::string> parsed_ids;

    std::size_t token_start = 0;

    while (token_start <= parameter_value.size())
    {
        const std::size_t separator_position = parameter_value.find(',', token_start);

        const std::size_t token_end = separator_position == std::string::npos ? parameter_value.size() : separator_position;

        const std::string token = parameter_value.substr(token_start, token_end - token_start);

        if (token.empty())
        {
            result.issues.push_back(ActionTypeAllowlistParseStatus::EMPTY_TOKEN);
        }
        else if (containsWhitespace(token))
        {
            result.issues.push_back(ActionTypeAllowlistParseStatus::INVALID_IDENTIFIER);
        }
        else
        {
            const auto insertion_result = parsed_ids.insert(token);

            if (!insertion_result.second)
            {
                result.issues.push_back(ActionTypeAllowlistParseStatus::DUPLICATE_IDENTIFIER);
            }
        }

        if (separator_position == std::string::npos)
        {
            break;
        }

        token_start = separator_position + 1;
    }

    if (result.issues.empty())
    {
        result.status = ActionTypeAllowlistParseStatus::VALID;

        result.action_type_ids = std::move(parsed_ids);
    }
    else
    {
        result.status = result.issues.front();
    }

    return result;
}

} // namespace runtime
