#ifndef EVENT_HISTORY_QUERY_HPP
#define EVENT_HISTORY_QUERY_HPP

#include "runtime/event_logger/event_history_filter.hpp"
#include "runtime/event_logger/event_results.hpp"

namespace runtime
{

[[nodiscard]]
EventHistorySnapshot filterEventHistory(
    const EventHistorySnapshot& history,
    const EventHistoryFilter& filter);

} // namespace runtime

#endif // EVENT_HISTORY_QUERY_HPP
