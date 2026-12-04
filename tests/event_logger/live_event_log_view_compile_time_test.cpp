#include "runtime/event_logger/live_event_log_view.hpp"

#include <type_traits>
#include <utility>

namespace runtime
{

static_assert(std::is_constructible_v<LiveEventLogView, IEventHistoryReader&>, "LiveEventLogView must accept a read-only history reader");

static_assert(!std::is_copy_constructible_v<LiveEventLogView>,"LiveEventLogView must not be copy constructible");

static_assert(!std::is_copy_assignable_v<LiveEventLogView>, "LiveEventLogView must not be copy assignable");

static_assert(std::is_same_v<decltype(std::declval<LiveEventLogView&>().refresh()), void>, "refresh must return void");

static_assert(std::is_same_v<decltype(std::declval<const LiveEventLogView&>().getVisibleEvents()), const EventHistorySnapshot&>,
    "getVisibleEvents must expose a const snapshot reference");

} // namespace runtime
