#include "runtime/event_logger/event_log_viewer_session.hpp"

#include <istream>
#include <ostream>
#include <type_traits>
#include <utility>

namespace runtime
{

static_assert(std::is_constructible_v<EventLogViewerSession, IEventHistoryReader&>, "EventLogViewerSession must accept a history reader");

static_assert(!std::is_copy_constructible_v<EventLogViewerSession>, "EventLogViewerSession must not be copy constructible");

static_assert(!std::is_copy_assignable_v<EventLogViewerSession>, "EventLogViewerSession must not be copy assignable");

static_assert(std::is_same_v<decltype(std::declval<EventLogViewerSession&>().run(std::declval<std::istream&>(), std::declval<std::ostream&>())), void>,
    "run must accept input and output streams and return void");

} // namespace runtime
