#pragma once

#include <cstdint>

namespace runtime::execution
{

enum class ExecutorHealthStatus : std::uint8_t
{
    HEALTHY,
    UNHEALTHY,
    NOT_ESTABLISHED
};

} // namespace runtime::execution

