
#include "runtime/event_logger/event_log_terminal_presenter.hpp"

#include <iosfwd>
#include <type_traits>
#include <utility>

namespace runtime
{

static_assert(std::is_default_constructible_v<EventLogTerminalPresenter>, "EventLogTerminalPresenter must be default constructible");

static_assert(std::is_same_v<decltype(std::declval<const EventLogTerminalPresenter&>().renderMenu(std::declval<std::ostream&>())), void>,
    "renderMenu must return void");

static_assert(std::is_same_v<decltype(std::declval<const EventLogTerminalPresenter&>().renderLiveLogs(std::declval<const LiveEventLogView&>(),
    std::declval<std::ostream&>())), void>, "renderLiveLogs must accept a const LiveEventLogView");

static_assert(std::is_same_v<decltype(std::declval<const EventLogTerminalPresenter&>().renderHistoricalRecords(std::declval<const HistoricalEventRecordsView&>(),
    std::declval<std::ostream&>())), void>, "renderHistoricalRecords must accept a const HistoricalEventRecordsView");


static_assert(std::is_same_v<decltype(std::declval<const EventLogTerminalPresenter&>().renderHistoricalMenu(std::declval<std::ostream&>())), void>,
    "renderHistoricalMenu must return void");

static_assert(std::is_same_v<decltype(std::declval<const EventLogTerminalPresenter&>().renderDomainOptions(std::declval<std::ostream&>())), void>,
    "renderDomainOptions must return void");

static_assert(std::is_same_v<decltype(std::declval<const EventLogTerminalPresenter&>().renderSourceOptions(std::declval<std::ostream&>())), void>,
    "renderSourceOptions must return void");

static_assert(std::is_same_v<decltype(std::declval<const EventLogTerminalPresenter&>().renderEventTypeOptions(std::declval<std::ostream&>())), void>,
    "renderEventTypeOptions must return void");

} // namespace runtime
