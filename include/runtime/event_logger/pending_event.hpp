#ifndef PENDING_EVENT_HPP
#define PENDING_EVENT_HPP

#include "runtime/common/event_id.hpp"
#include "runtime/event_logger/event_data.hpp"
#include "runtime/event_logger/event_timestamp.hpp"

#include <utility>

namespace runtime
{

class PendingEvent
{
private:
    const EventId event_id_;
    const EventTimestamp timestamp_;
    const EventData data_;

public:
    PendingEvent(EventId event_id, EventTimestamp timestamp, EventData data)
        : event_id_(std::move(event_id)), timestamp_(timestamp), data_(std::move(data))
    {
    }

    PendingEvent(const PendingEvent&) = default;
    PendingEvent(PendingEvent&&) = default;

    PendingEvent& operator=(const PendingEvent&) = delete;
    PendingEvent& operator=(PendingEvent&&) = delete;

    [[nodiscard]]
    const EventId& getEventId() const noexcept
    {
        return event_id_;
    }

    [[nodiscard]]
    EventTimestamp getTimestamp() const noexcept
    {
        return timestamp_;
    }

    [[nodiscard]]
    const EventData& getData() const noexcept
    {
        return data_;
    }
};

} // namespace runtime

#endif // PENDING_EVENT_HPP
