#include "runtime/event_logger/event_history_filter.hpp"
#include "runtime/event_logger/event_history_query.hpp"
#include "runtime/event_logger/event_type.hpp"

#include <type_traits>
#include <utility>

namespace runtime
{

static_assert(std::is_same_v<decltype(EventHistoryFilter{}.domain), std::optional<EventDomain>>, "EventHistoryFilter must support an optional domain filter");

static_assert(std::is_same_v<decltype(EventHistoryFilter{}.source), std::optional<EventSource>>, "EventHistoryFilter must support an optional source filter");

static_assert(std::is_same_v<decltype(EventHistoryFilter{}.event_type), std::optional<EventType>>, "EventHistoryFilter must support an optional event type filter");

static_assert(std::is_same_v<decltype(EventHistoryFilter{}.start_time), std::optional<EventTimestamp>>, "EventHistoryFilter must support an optional start timestamp");

static_assert(std::is_same_v<decltype(EventHistoryFilter{}.end_time), std::optional<EventTimestamp>>, "EventHistoryFilter must support an optional end timestamp");

static_assert(std::is_same_v<decltype(filterEventHistory(std::declval<const EventHistorySnapshot&>(), std::declval<const EventHistoryFilter&>())), 
    EventHistorySnapshot>, "filterEventHistory must return EventHistorySnapshot");

} // namespace runtime
