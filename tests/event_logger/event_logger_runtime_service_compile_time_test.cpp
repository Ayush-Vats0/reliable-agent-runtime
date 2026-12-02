#include "runtime/event_logger/event_logger_runtime_service.hpp"
#include "runtime/event_logger/event_logger.hpp"

#include <type_traits>

namespace runtime
{

static_assert(std::is_abstract_v<IEventLoggerRuntimeService>, "IEventLoggerRuntimeService must remain an abstract interface");

static_assert(std::has_virtual_destructor_v<IEventLoggerRuntimeService>, "IEventLoggerRuntimeService must have a virtual destructor");

static_assert(std::is_base_of_v<IEventSubmissionService, IEventLoggerRuntimeService>, "Runtime service must include event submission");

static_assert(std::is_base_of_v<IEventCompletionSource, IEventLoggerRuntimeService>, "Runtime service must include completion queries");

static_assert(std::is_base_of_v<IEventLoggerRuntimeService, EventLogger>, "EventLogger must implement the unified runtime service");

static_assert(!std::is_abstract_v<EventLogger>, "EventLogger must implement all runtime service operations");

static_assert(std::is_same_v<decltype(std::declval<IEventLoggerRuntimeService&>().processNext(std::declval<MonotonicTimePoint>())), EventAppendAttemptResult>,
    "processNext must return EventAppendAttemptResult");

static_assert(std::is_same_v<decltype(std::declval<IEventLoggerRuntimeService&>().reconcileHead()), EventReconciliationResult>,
    "reconcileHead must return EventReconciliationResult");

} // namespace runtime
