#include "runtime/event_logger/historical_event_records_view.hpp"
#include "runtime/event_logger/event_history_query.hpp"

#include <utility>

namespace runtime
{

HistoricalEventRecordsView::HistoricalEventRecordsView(IEventHistoryReader& history_reader)
    : history_reader_(history_reader), filter_(), visible_events_(history_reader_.getSnapshot())
{
}

void HistoricalEventRecordsView::setFilter(const EventHistoryFilter& filter)
{
    EventHistorySnapshot history = history_reader_.getSnapshot();

    EventHistorySnapshot filtered_events = filterEventHistory(history, filter);

    visible_events_.swap(filtered_events);
    filter_ = filter;
}

void HistoricalEventRecordsView::refresh()
{
    EventHistorySnapshot history = history_reader_.getSnapshot();

    EventHistorySnapshot filtered_events = filterEventHistory(history, filter_);

    visible_events_.swap(filtered_events);
}

const EventHistoryFilter& HistoricalEventRecordsView::getFilter() const noexcept
{
    return filter_;
}

const EventHistorySnapshot& HistoricalEventRecordsView::getVisibleEvents() const noexcept
{
    return visible_events_;
}

} // namespace runtime
