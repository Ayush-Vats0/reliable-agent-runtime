#ifndef RUNTIME_LATE_RESOLUTION_STATUS_HPP
#define RUNTIME_LATE_RESOLUTION_STATUS_HPP

#include <cstdint>

namespace runtime
{

enum class LateResolutionStatus : std::uint8_t
{
    PROCESSED,
    RETAINED_UNRESOLVED,
    REJECTED,
    COORDINATION_HOLD_ACTIVE
};

} // namespace runtime

#endif // RUNTIME_LATE_RESOLUTION_STATUS_HPP
