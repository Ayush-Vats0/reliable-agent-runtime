#include "runtime/event_logger/event_history_query.hpp"
#include "runtime/event_logger/event_payload.hpp"

#include <utility>

namespace runtime
{

namespace
{

bool matchesEventType(const EventPayload& payload, EventType event_type)
{
    switch (event_type)
    {
        case EventType::RESTRICTION_REGISTERED:
            return std::holds_alternative<RestrictionRegisteredEvent>(payload);

        case EventType::RESTRICTION_RELEASED:
            return std::holds_alternative<RestrictionReleasedEvent>(payload);

        case EventType::RESTRICTION_EXPIRED:
            return std::holds_alternative<RestrictionExpiredEvent>(payload);

        case EventType::EXECUTION_AUTHORIZATION_INTENT:
            return std::holds_alternative<ExecutionAuthorizationIntentEvent>(payload);

        case EventType::LATE_RESOLUTION_WARNING:
            return std::holds_alternative<LateResolutionWarningEvent>(payload);

        case EventType::OPERATION_ATTEMPT_DISPOSITION:
           return std::holds_alternative<OperationAttemptDispositionEvent>(payload);
    }

    return false;
}

bool matchesFilter(const EventRecord& record, const EventHistoryFilter& filter)
{
    const PendingEvent& event = record.getEvent();
    const EventData& data = event.getData();
    const EventTimestamp timestamp = event.getTimestamp();

    if (filter.domain && data.domain != *filter.domain)
    {
        return false;
    }

    if (filter.source && data.source != *filter.source)
    {
        return false;
    }

    if (filter.event_type && !matchesEventType(data.payload, *filter.event_type))
    {
        return false;
    }

    if (filter.start_time && timestamp < *filter.start_time)
    {
        return false;
    }

    if (filter.end_time && timestamp > *filter.end_time)
    {
        return false;
    }

    return true;
}

} // namespace

EventHistorySnapshot filterEventHistory(const EventHistorySnapshot& history, const EventHistoryFilter& filter)
{
    EventHistorySnapshot filtered_history;
    filtered_history.reserve(history.size());

    for (const EventRecord& record : history)
    {
        if (matchesFilter(record, filter))
        {
            filtered_history.push_back(record);
        }
    }

    return filtered_history;
}

} // namespace runtime
