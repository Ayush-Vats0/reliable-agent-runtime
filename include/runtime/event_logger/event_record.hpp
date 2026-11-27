#ifndef EVENT_RECORD_HPP
#define EVENT_RECORD_HPP

#include "runtime/event_logger/pending_event.hpp"

#include <cstdint>
#include <stdexcept>
#include <utility>

namespace runtime
{

class EventRecord
{
private:
    const PendingEvent event_;
    const std::uint64_t append_sequence_;

public:
    EventRecord(PendingEvent event, std::uint64_t append_sequence)
        : event_(std::move(event)), append_sequence_(append_sequence)
    {
        if (append_sequence_ == 0)
        {
            throw std::invalid_argument("Event append sequence must be greater than zero");
        }
    }

    EventRecord(const EventRecord&) = default;
    EventRecord(EventRecord&&) = default;

    EventRecord& operator=(const EventRecord&) = delete;
    EventRecord& operator=(EventRecord&&) = delete;

    [[nodiscard]]
    const PendingEvent& getEvent() const noexcept
    {
        return event_;
    }

    [[nodiscard]]
    std::uint64_t getAppendSequence() const noexcept
    {
        return append_sequence_;
    }
};

} // namespace runtime

#endif // EVENT_RECORD_HPP
