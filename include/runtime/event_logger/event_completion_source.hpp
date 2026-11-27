#ifndef EVENT_COMPLETION_SOURCE_HPP
#define EVENT_COMPLETION_SOURCE_HPP

#include "runtime/common/event_id.hpp"
#include "runtime/event_logger/event_statuses.hpp"

namespace runtime
{

class IEventCompletionSource
{
public:
    virtual ~IEventCompletionSource() = default;

    [[nodiscard]]
    virtual EventCompletionStatus getCompletionStatus(const EventId& event_id) const = 0;
};

} // namespace runtime

#endif // EVENT_COMPLETION_SOURCE_HPP
