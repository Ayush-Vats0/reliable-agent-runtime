#include "runtime/event_logger/event_log_terminal_presenter.hpp"
#include "runtime/event_logger/event_payload.hpp"
#include <ctime>
#include <sstream>
#include <string>
#include <chrono>
#include <iomanip>
#include <ostream>

namespace runtime
{

namespace
{

const char* domainName(EventDomain domain)
{
    switch (domain)
    {
        case EventDomain::RESTRICTION: return "RESTRICTION";
        case EventDomain::RUNTIME: return "RUNTIME";
        case EventDomain::EXECUTION: return "EXECUTION";
        case EventDomain::DIAGNOSTIC: return "DIAGNOSTIC";
    }

    return "UNKNOWN";
}

const char* sourceName(EventSource source)
{
    switch (source)
    {
        case EventSource::RESTRICTION_REGISTRY:
            return "RESTRICTION_REGISTRY";

        case EventSource::OPERATION_REGISTRY:
            return "OPERATION_REGISTRY";

        case EventSource::RUNTIME_CONTROLLER:
            return "RUNTIME_CONTROLLER";

        case EventSource::ACTION_EXECUTOR:
            return "ACTION_EXECUTOR";

        case EventSource::EVENT_LOGGER:
            return "EVENT_LOGGER";
    }

    return "UNKNOWN";
}

const char* eventTypeName(EventType event_type)
{
    switch (event_type)
    {
        case EventType::RESTRICTION_REGISTERED:
            return "RESTRICTION_REGISTERED";

        case EventType::RESTRICTION_RELEASED:
            return "RESTRICTION_RELEASED";

        case EventType::RESTRICTION_EXPIRED:
            return "RESTRICTION_EXPIRED";

        case EventType::EXECUTION_AUTHORIZATION_INTENT:
            return "EXECUTION_AUTHORIZATION_INTENT";

        case EventType::LATE_RESOLUTION_WARNING:
            return "LATE_RESOLUTION_WARNING";

        case EventType::OPERATION_ATTEMPT_DISPOSITION:
            return "OPERATION_ATTEMPT_DISPOSITION";
    }

    return "UNKNOWN";
}

const char* eventTypeName(const EventPayload& payload)
{
    if (std::holds_alternative<RestrictionRegisteredEvent>(payload))
        return "RESTRICTION_REGISTERED";

    if (std::holds_alternative<OperationAttemptDispositionEvent>(payload))
        return "OPERATION_ATTEMPT_DISPOSITION";

    if (std::holds_alternative<RestrictionReleasedEvent>(payload))
        return "RESTRICTION_RELEASED";

    if (std::holds_alternative<RestrictionExpiredEvent>(payload))
        return "RESTRICTION_EXPIRED";

    if (std::holds_alternative<ExecutionAuthorizationIntentEvent>(payload))
        return "EXECUTION_AUTHORIZATION_INTENT";

    if (std::holds_alternative<LateResolutionWarningEvent>(payload))
        return "LATE_RESOLUTION_WARNING";

    return "UNKNOWN";
}

std::string formatTimestampUtc(const EventTimestamp& timestamp)
{
    using namespace std::chrono;

    const auto elapsed = timestamp.time_since_epoch();
    const auto whole_seconds = floor<seconds>(elapsed);

    const auto millisecond_part = duration_cast<milliseconds>(elapsed - whole_seconds).count();

    const EventTimestamp seconds_timestamp{whole_seconds};

    const std::time_t raw_time = system_clock::to_time_t(seconds_timestamp);

    std::tm utc_time{};

    if (gmtime_r(&raw_time, &utc_time) == nullptr)
    {
        return "INVALID_TIMESTAMP";
    }

    std::ostringstream formatted;

    formatted << std::put_time(&utc_time, "%Y-%m-%dT%H:%M:%S")
              << '.'
              << std::setw(3) << std::setfill('0') << millisecond_part
              << 'Z';

    return formatted.str();
}

void renderEventRecords(const EventHistorySnapshot& records, std::ostream& output)
{
    output << "--------------------------------------------------------------------------------\n";
    output << std::left
           << std::setw(10) << "SEQUENCE"
           << std::setw(28) << "TIMESTAMP_UTC"
           << std::setw(24) << "DOMAIN"
           << std::setw(32) << "SOURCE"
           << "EVENT TYPE\n";

    output << "--------------------------------------------------------------------------------\n";

    for (const EventRecord& record : records)
    {
        const PendingEvent& event = record.getEvent();
        const EventData& data = event.getData();

        const auto timestamp_ms = std::chrono::duration_cast<std::chrono::milliseconds>(event.getTimestamp().time_since_epoch()).count();

        output << std::left
               << std::setw(10) << record.getAppendSequence()
               << std::setw(28) << formatTimestampUtc(event.getTimestamp())
               << std::setw(24) << domainName(data.domain)
               << std::setw(32) << sourceName(data.source)
               << eventTypeName(data.payload)
               << '\n';
    }

    output << "--------------------------------------------------------------------------------\n";
    output << "Total records: " << records.size() << '\n';
}

void renderActiveFilters(const EventHistoryFilter& filter, std::ostream& output)
{
    output << "\nActive filters:\n";

    output << "  Domain: ";
    output << (filter.domain ? domainName(*filter.domain) : "ANY") << '\n';

    output << "  Source: ";
    output << (filter.source ? sourceName(*filter.source) : "ANY") << '\n';

    output << "  Event type: ";
    output << (filter.event_type ? eventTypeName(*filter.event_type) : "ANY") << '\n';

    output << "  Start timestamp (ms): ";
    if (filter.start_time)
    {
        output << std::chrono::duration_cast<std::chrono::milliseconds>(filter.start_time->time_since_epoch()).count();
    }
    else
    {
        output << "UNSET";
    }
    output << '\n';

    output << "  End timestamp (ms): ";
    if (filter.end_time)
    {
        output << std::chrono::duration_cast<std::chrono::milliseconds>(filter.end_time->time_since_epoch()).count();
    }
    else
    {
        output << "UNSET";
    }
    output << '\n';
}

} // namespace

void EventLogTerminalPresenter::renderMenu(std::ostream& output) const
{
    output << "\n========================================\n";
    output << "          EVENT LOG VIEWER\n";
    output << "========================================\n";
    output << "1. Live Logs\n";
    output << "2. Historical Records\n";
    output << "0. Return to host application\n";
    output << "========================================\n";
}

void EventLogTerminalPresenter::renderLiveLogs(const LiveEventLogView& view, std::ostream& output) const
{
    output << "\n========== LIVE LOGS ==========\n";
    renderEventRecords(view.getVisibleEvents(), output);
}

void EventLogTerminalPresenter::renderHistoricalMenu(std::ostream& output) const
{
    output << "\n========================================\n";
    output << "       HISTORICAL RECORDS MENU\n";
    output << "========================================\n";
    output << "1. Refresh and display records\n";
    output << "2. Set or clear domain filter\n";
    output << "3. Set or clear source filter\n";
    output << "4. Set or clear event-type filter\n";
    output << "5. Set or clear start timestamp\n";
    output << "6. Set or clear end timestamp\n";
    output << "7. Clear all filters\n";
    output << "0. Return to Viewer menu\n";
    output << "========================================\n";
}

void EventLogTerminalPresenter::renderDomainOptions(std::ostream& output) const
{
    output << "\nDomain filter:\n";
    output << "0. Any domain\n";
    output << "1. RESTRICTION\n";
    output << "2. RUNTIME\n";
    output << "3. EXECUTION\n";
    output << "4. DIAGNOSTIC\n";
}

void EventLogTerminalPresenter::renderSourceOptions(std::ostream& output) const
{
    output << "\nSource filter:\n";
    output << "0. Any source\n";
    output << "1. RESTRICTION_REGISTRY\n";
    output << "2. OPERATION_REGISTRY\n";
    output << "3. RUNTIME_CONTROLLER\n";
    output << "4. ACTION_EXECUTOR\n";
    output << "5. EVENT_LOGGER\n";
}

void EventLogTerminalPresenter::renderEventTypeOptions(std::ostream& output) const
{
    output << "\nEvent-type filter:\n";
    output << "0. Any event type\n";
    output << "1. RESTRICTION_REGISTERED\n";
    output << "2. RESTRICTION_RELEASED\n";
    output << "3. RESTRICTION_EXPIRED\n";
    output << "4. EXECUTION_AUTHORIZATION_INTENT\n";
    output << "5. LATE_RESOLUTION_WARNING\n";
    output << "6. OPERATION_ATTEMPT_DISPOSITION\n";
}

void EventLogTerminalPresenter::renderHistoricalRecords(const HistoricalEventRecordsView& view, std::ostream& output) const
{
    output << "\n====== HISTORICAL RECORDS ======\n";

    renderActiveFilters(view.getFilter(), output);
    renderEventRecords(view.getVisibleEvents(), output);
}

} // namespace runtime
