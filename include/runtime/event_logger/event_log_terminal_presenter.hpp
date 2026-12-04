#ifndef EVENT_LOG_TERMINAL_PRESENTER_HPP
#define EVENT_LOG_TERMINAL_PRESENTER_HPP

#include "runtime/event_logger/live_event_log_view.hpp"
#include "runtime/event_logger/historical_event_records_view.hpp"

#include <iosfwd>

namespace runtime
{

class EventLogTerminalPresenter final
{
public:
    EventLogTerminalPresenter() = default;

    void renderMenu(std::ostream& output) const;

    void renderLiveLogs(const LiveEventLogView& view, std::ostream& output) const;

    void renderHistoricalMenu(std::ostream& output) const;

    void renderDomainOptions(std::ostream& output) const;

    void renderSourceOptions(std::ostream& output) const;

    void renderEventTypeOptions(std::ostream& output) const;

    void renderHistoricalRecords(const HistoricalEventRecordsView& view, std::ostream& output) const;
};

} // namespace runtime

#endif // EVENT_LOG_TERMINAL_PRESENTER_HPP
