#include "runtime/event_logger/live_event_log_view.hpp"

#include <utility>

namespace runtime
{

LiveEventLogView::LiveEventLogView(IEventHistoryReader& history_reader) : history_reader_(history_reader), visible_events_(history_reader_.getSnapshot())
{
}

void LiveEventLogView::refresh()
{
    EventHistorySnapshot refreshed_events = history_reader_.getSnapshot();

    visible_events_.swap(refreshed_events);
}

const EventHistorySnapshot& LiveEventLogView::getVisibleEvents() const noexcept
{
    return visible_events_;
}

} // namespace runtime
