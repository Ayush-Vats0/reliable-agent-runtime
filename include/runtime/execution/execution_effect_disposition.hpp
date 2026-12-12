#pragma once

#include <cstdint>

namespace runtime::execution
{

enum class ExecutionEffectDisposition : std::uint8_t
{
    NO_EFFECT_CONFIRMED,
    EFFECT_CONFIRMED,
    EFFECT_UNKNOWN
};

} // namespace runtime::execution

