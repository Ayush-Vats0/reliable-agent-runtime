#ifndef EVENT_LOG_VIEWER_SESSION_HPP
#define EVENT_LOG_VIEWER_SESSION_HPP

#include "runtime/event_logger/event_history_reader.hpp"
#include "runtime/event_logger/live_event_log_view.hpp"
#include "runtime/event_logger/historical_event_records_view.hpp"
#include "runtime/event_logger/event_log_terminal_presenter.hpp"

#include <iosfwd>

namespace runtime
{

class EventLogViewerSession final
{
private:
    LiveEventLogView live_view_;
    HistoricalEventRecordsView historical_view_;
    EventLogTerminalPresenter presenter_;

    bool runHistoricalRecords(std::istream& input, std::ostream& output);

public:
    explicit EventLogViewerSession(IEventHistoryReader& history_reader);

    EventLogViewerSession(const EventLogViewerSession&) = delete;

    EventLogViewerSession& operator=(const EventLogViewerSession&) = delete;

    EventLogViewerSession(EventLogViewerSession&&) = delete;

    EventLogViewerSession& operator=(EventLogViewerSession&&) = delete;

    void run(std::istream& input, std::ostream& output);
};

} // namespace runtime

#endif // EVENT_LOG_VIEWER_SESSION_HPP
