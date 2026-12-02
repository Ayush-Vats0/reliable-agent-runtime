#ifndef EVENT_LOGGER_RUNTIME_SERVICE_HPP
#define EVENT_LOGGER_RUNTIME_SERVICE_HPP

#include "runtime/event_logger/event_submission_service.hpp"
#include "runtime/event_logger/event_completion_source.hpp"
#include "runtime/event_logger/event_results.hpp"
#include "runtime/event_logger/event_timestamp.hpp"

namespace runtime
{

class IEventLoggerRuntimeService
    : public IEventSubmissionService,
      public IEventCompletionSource
{
public:
    virtual ~IEventLoggerRuntimeService() = default;

    [[nodiscard]]
    virtual EventAppendAttemptResult processNext(MonotonicTimePoint now) = 0;

    [[nodiscard]]
    virtual EventReconciliationResult reconcileHead() = 0;
};

} // namespace runtime

#endif // EVENT_LOGGER_RUNTIME_SERVICE_HPP

