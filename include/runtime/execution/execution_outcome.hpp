#pragma once

#include <cstdint>

namespace runtime::execution
{

enum class ExecutionOutcome : std::uint8_t
{
    CONFIRMED_SUCCESS,
    CONFIRMED_FAILURE,
    PENDING,
    UNKNOWN
};

} // namespace runtime::execution
