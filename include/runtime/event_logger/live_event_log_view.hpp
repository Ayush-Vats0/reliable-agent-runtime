#ifndef LIVE_EVENT_LOG_VIEW_HPP
#define LIVE_EVENT_LOG_VIEW_HPP

#include "runtime/event_logger/event_history_reader.hpp"

namespace runtime
{

class LiveEventLogView final
{
private:
    IEventHistoryReader& history_reader_;
    EventHistorySnapshot visible_events_;

public:
    explicit LiveEventLogView(IEventHistoryReader& history_reader);

    LiveEventLogView(const LiveEventLogView&) = delete;
    LiveEventLogView& operator=(const LiveEventLogView&) = delete;

    LiveEventLogView(LiveEventLogView&&) = delete;
    LiveEventLogView& operator=(LiveEventLogView&&) = delete;

    // Obtains a fresh snapshot of committed event history.
    void refresh();

    // Returns the currently displayed event snapshot.
    [[nodiscard]]
    const EventHistorySnapshot& getVisibleEvents() const noexcept;
};

} // namespace runtime

#endif // LIVE_EVENT_LOG_VIEW_HPP

