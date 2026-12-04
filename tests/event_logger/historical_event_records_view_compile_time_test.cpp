#include "runtime/event_logger/historical_event_records_view.hpp"

#include <type_traits>
#include <utility>

namespace runtime
{

static_assert(std::is_constructible_v<HistoricalEventRecordsView, IEventHistoryReader&>, "HistoricalEventRecordsView must accept a read-only history reader");

static_assert(!std::is_copy_constructible_v<HistoricalEventRecordsView>, "HistoricalEventRecordsView must not be copy constructible");

static_assert(!std::is_copy_assignable_v<HistoricalEventRecordsView>, "HistoricalEventRecordsView must not be copy assignable");

static_assert(std::is_same_v<decltype(std::declval<HistoricalEventRecordsView&>().setFilter(std::declval<const EventHistoryFilter&>())), void>,
    "setFilter must return void");

static_assert(std::is_same_v<decltype(std::declval<HistoricalEventRecordsView&>().refresh()), void>,
    "refresh must return void");

static_assert(std::is_same_v<decltype(std::declval<const HistoricalEventRecordsView&>().getFilter()), const EventHistoryFilter&>,
    "getFilter must expose a const filter reference");

static_assert(std::is_same_v<decltype(std::declval<const HistoricalEventRecordsView&>().getVisibleEvents()), const EventHistorySnapshot&>,
    "getVisibleEvents must expose a const snapshot reference");

} // namespace runtime
