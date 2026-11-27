#ifndef EVENT_DATA_HPP
#define EVENT_DATA_HPP

#include "runtime/event_logger/event_domain.hpp"
#include "runtime/event_logger/event_source.hpp"
#include "runtime/event_logger/event_payload.hpp"

#include <utility>

namespace runtime
{

struct EventData
{
    EventDomain domain;
    EventSource source;
    EventPayload payload;

    EventData(EventDomain event_domain, EventSource event_source, EventPayload event_payload)
        : domain(event_domain), source(event_source), payload(std::move(event_payload))
    {
    }
};

} // namespace runtime

#endif // EVENT_DATA_HPP
