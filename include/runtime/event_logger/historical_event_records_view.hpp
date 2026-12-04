#ifndef HISTORICAL_EVENT_RECORDS_VIEW_HPP
#define HISTORICAL_EVENT_RECORDS_VIEW_HPP

#include "runtime/event_logger/event_history_reader.hpp"
#include "runtime/event_logger/event_history_filter.hpp"

namespace runtime
{

class HistoricalEventRecordsView final
{
private:
    IEventHistoryReader& history_reader_;
    EventHistoryFilter filter_;
    EventHistorySnapshot visible_events_;

public:
    explicit HistoricalEventRecordsView(IEventHistoryReader& history_reader);

    HistoricalEventRecordsView(const HistoricalEventRecordsView&) = delete;

    HistoricalEventRecordsView& operator=(const HistoricalEventRecordsView&) = delete;

    HistoricalEventRecordsView(HistoricalEventRecordsView&&) = delete;

    HistoricalEventRecordsView& operator=(HistoricalEventRecordsView&&) = delete;

    // Applies a new filter and refreshes the visible records.
    void setFilter(const EventHistoryFilter& filter);

    // Refreshes records using the currently selected filter.
    void refresh();

    [[nodiscard]]
    const EventHistoryFilter& getFilter() const noexcept;

    [[nodiscard]]
    const EventHistorySnapshot& getVisibleEvents() const noexcept;
};

} // namespace runtime

#endif // HISTORICAL_EVENT_RECORDS_VIEW_HPP
