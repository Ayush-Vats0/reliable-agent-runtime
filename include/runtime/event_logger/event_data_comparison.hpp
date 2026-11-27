#ifndef EVENT_DATA_COMPARISON_HPP
#define EVENT_DATA_COMPARISON_HPP

#include "runtime/event_logger/event_data.hpp"
#include "runtime/event_logger/pending_event.hpp"

namespace runtime
{

[[nodiscard]]
bool eventDataEquals(
    const EventData& lhs,
    const EventData& rhs);

[[nodiscard]]
bool pendingEventContentEquals(
    const PendingEvent& lhs,
    const PendingEvent& rhs);

} // namespace runtime

#endif // EVENT_DATA_COMPARISON_HPP
