#ifndef EVENT_SUBMISSION_SERVICE_HPP
#define EVENT_SUBMISSION_SERVICE_HPP

#include "runtime/event_logger/event_data.hpp"
#include "runtime/event_logger/pending_event.hpp"
#include "runtime/event_logger/event_results.hpp"

namespace runtime
{

class IEventSubmissionService
{
public:
    virtual ~IEventSubmissionService() = default;

    [[nodiscard]]
    virtual PendingEvent createEvent(EventData data) = 0;

    [[nodiscard]]
    virtual EventSubmissionResult submit(const PendingEvent& event) = 0;
};

} // namespace runtime

#endif // EVENT_SUBMISSION_SERVICE_HPP
