#ifndef EVENT_HISTORY_FILTER_HPP
#define EVENT_HISTORY_FILTER_HPP

#include "runtime/event_logger/event_domain.hpp"
#include "runtime/event_logger/event_source.hpp"
#include "runtime/event_logger/event_timestamp.hpp"
#include "runtime/event_logger/event_type.hpp"

#include <optional>

namespace runtime
{

struct EventHistoryFilter
{
    std::optional<EventDomain> domain;
    std::optional<EventSource> source;
    std::optional<EventType> event_type;

    std::optional<EventTimestamp> start_time;
    std::optional<EventTimestamp> end_time;
};

} // namespace runtime

#endif // EVENT_HISTORY_FILTER_HPP

