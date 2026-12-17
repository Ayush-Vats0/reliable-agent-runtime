#ifndef APP_SEQUENTIAL_IDENTIFIER_PROVIDER_HPP
#define APP_SEQUENTIAL_IDENTIFIER_PROVIDER_HPP

#include "runtime/runtime_controller/identifier_provider.hpp"

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>

namespace app
{

class SequentialIdentifierProvider final
    : public runtime::IdentifierProvider
{
public:
    [[nodiscard]]
    runtime::OperationId nextOperationId() override
    {
        return runtime::OperationId(nextIdentifier("operation-", operation_counter_));
    }

    [[nodiscard]]
    runtime::AttemptId nextAttemptId() override
    {
        return runtime::AttemptId(nextIdentifier("attempt-", attempt_counter_));
    }

    [[nodiscard]]
    runtime::RestrictionId nextRestrictionId() override
    {
        return runtime::RestrictionId(nextIdentifier("restriction-", restriction_counter_));
    }

private:
    std::uint64_t operation_counter_{0};
    std::uint64_t attempt_counter_{0};
    std::uint64_t restriction_counter_{0};

    static std::string nextIdentifier(
        const std::string& prefix,
        std::uint64_t& counter
    )
    {
        if (counter == std::numeric_limits<std::uint64_t>::max())
        {
            throw std::overflow_error("Identifier sequence exhausted: " + prefix);
        }

        ++counter;

        return prefix + std::to_string(counter);
    }
};

} // namespace app

#endif // APP_SEQUENTIAL_IDENTIFIER_PROVIDER_HPP
