#include "runtime/event_logger/event_log_viewer_session.hpp"

#include <chrono>
#include <istream>
#include <ostream>
#include <optional>
#include <string>

namespace runtime
{

namespace
{

bool readInteger(std::istream& input, std::ostream& output, const char* prompt, long long& value)
{
    std::string line;

    while (true)
    {
        output << prompt;

        if (!std::getline(input, line))
        {
            return false;
        }

        try
        {
            std::size_t parsed_characters = 0;
            const long long parsed_value = std::stoll(line, &parsed_characters);

            if (parsed_characters == line.size())
            {
                value = parsed_value;
                return true;
            }
        }
        catch (...)
        {
            // Invalid input is handled below.
        }

        output << "Invalid input. Enter a whole number.\n";
    }
}

bool readTimestampFilter(std::istream& input, std::ostream& output, const char* prompt, std::optional<EventTimestamp>& target)
{
    std::string line;

    while (true)
    {
        output << prompt;

        if (!std::getline(input, line))
        {
            return false;
        }

        if (line == "clear")
        {
            target.reset();
            return true;
        }

        try
        {
            std::size_t parsed_characters = 0;
            const long long milliseconds_value = std::stoll(line, &parsed_characters);

            if (parsed_characters != line.size())
            {
                output << "Invalid input. Enter milliseconds or 'clear'.\n";
                continue;
            }

            using Milliseconds = std::chrono::milliseconds;

            const auto minimum_milliseconds = std::chrono::duration_cast<Milliseconds>(EventTimestamp::duration::min()).count();

            const auto maximum_milliseconds = std::chrono::duration_cast<Milliseconds>(EventTimestamp::duration::max()).count();

            if (milliseconds_value < minimum_milliseconds || milliseconds_value > maximum_milliseconds)
            {
                output << "Timestamp is outside the supported clock range.\n";
                continue;
            }

            const Milliseconds requested_duration{milliseconds_value};

            target = EventTimestamp{std::chrono::duration_cast<EventTimestamp::duration>(requested_duration)};

            return true;
        }
        catch (...)
        {
            output << "Invalid input. Enter milliseconds or 'clear'.\n";
        }
    }
}

} // namespace

EventLogViewerSession::EventLogViewerSession(IEventHistoryReader& history_reader)
    : live_view_(history_reader), historical_view_(history_reader)
{
}

void EventLogViewerSession::run(std::istream& input, std::ostream& output)
{
    long long selection = 0;

    while (true)
    {
        presenter_.renderMenu(output);

        if (!readInteger(input, output, "Select an option: ", selection))
        {
            output << "\nViewer input ended. Returning to host.\n";
            return;
        }

        if (selection == 1)
        {
            live_view_.refresh();
            presenter_.renderLiveLogs(live_view_, output);
        }
        else if (selection == 2)
        {
            if (!runHistoricalRecords(input, output))
            {
                output << "\nViewer input ended. Returning to host.\n";
                return;
            }
        }
        else if (selection == 0)
        {
            output << "Returning to host application.\n";
            return;
        }
        else
        {
            output << "Invalid selection. Please try again.\n";
        }
    }
}

bool EventLogViewerSession::runHistoricalRecords(std::istream& input, std::ostream& output)
{
    long long selection = 0;

    while (true)
    {
        presenter_.renderHistoricalMenu(output);

        if (!readInteger(input, output, "Select an option: ", selection))
        {
            return false;
        }

        EventHistoryFilter updated_filter = historical_view_.getFilter();

        if (selection == 1)
        {
            historical_view_.refresh();
            presenter_.renderHistoricalRecords(historical_view_, output);
        }
        else if (selection == 2)
        {
            presenter_.renderDomainOptions(output);

            long long value = 0;
            if (!readInteger(input, output, "Select domain: ", value))
                return false;

            switch (value)
            {
                case 0:
                    updated_filter.domain.reset();
                    break;
                case 1:
                    updated_filter.domain = EventDomain::RESTRICTION;
                    break;
                case 2:
                    updated_filter.domain = EventDomain::RUNTIME;
                    break;
                case 3:
                    updated_filter.domain = EventDomain::EXECUTION;
                    break;
                case 4:
                    updated_filter.domain = EventDomain::DIAGNOSTIC;
                    break;
                default:
                    output << "Invalid domain selection. Filter unchanged.\n";
                    continue;
            }

            historical_view_.setFilter(updated_filter);
            output << "Domain filter updated.\n";
        }
        else if (selection == 3)
        {
            presenter_.renderSourceOptions(output);

            long long value = 0;
            if (!readInteger(input, output, "Select source: ", value))
                return false;

            switch (value)
            {
                case 0:
                    updated_filter.source.reset();
                    break;
                case 1:
                    updated_filter.source = EventSource::RESTRICTION_REGISTRY;
                    break;
                case 2:
                    updated_filter.source = EventSource::OPERATION_REGISTRY;
                    break;
                case 3:
                    updated_filter.source = EventSource::RUNTIME_CONTROLLER;
                    break;
                case 4:
                    updated_filter.source = EventSource::ACTION_EXECUTOR;
                    break;
                case 5:
                    updated_filter.source = EventSource::EVENT_LOGGER;
                    break;
                default:
                    output << "Invalid source selection. Filter unchanged.\n";
                    continue;
            }

            historical_view_.setFilter(updated_filter);
            output << "Source filter updated.\n";
        }
        else if (selection == 4)
        {
            presenter_.renderEventTypeOptions(output);

            long long value = 0;
            if (!readInteger(input, output, "Select event type: ", value))
                return false;

            switch (value)
            {
                case 0:
                    updated_filter.event_type.reset();
                    break;
                case 1:
                    updated_filter.event_type = EventType::RESTRICTION_REGISTERED;
                    break;
                case 2:
                    updated_filter.event_type = EventType::RESTRICTION_RELEASED;
                    break;
                case 3:
                    updated_filter.event_type = EventType::RESTRICTION_EXPIRED;
                    break;
                case 4:
                    updated_filter.event_type = EventType::EXECUTION_AUTHORIZATION_INTENT;
                    break;
                case 5:
                    updated_filter.event_type = EventType::LATE_RESOLUTION_WARNING;
                    break;
                case 6:
                    updated_filter.event_type = EventType::OPERATION_ATTEMPT_DISPOSITION;
                    break;
                default:
                    output << "Invalid event-type selection. Filter unchanged.\n";
                    continue;
            }

            historical_view_.setFilter(updated_filter);
            output << "Event-type filter updated.\n";
        }
        else if (selection == 5)
        {
            if (!readTimestampFilter(input, output, "Start timestamp in milliseconds (or 'clear'): ", updated_filter.start_time))
            {
                return false;
            }

            historical_view_.setFilter(updated_filter);
            output << "Start timestamp filter updated.\n";
        }
        else if (selection == 6)
        {
            if (!readTimestampFilter(input, output, "End timestamp in milliseconds (or 'clear'): ", updated_filter.end_time))
            {
                return false;
            }

            historical_view_.setFilter(updated_filter);
            output << "End timestamp filter updated.\n";
        }
        else if (selection == 7)
        {
            updated_filter = EventHistoryFilter{};
            historical_view_.setFilter(updated_filter);
            output << "All Historical Records filters cleared.\n";
        }
        else if (selection == 0)
        {
            return true;
        }
        else
        {
            output << "Invalid selection. Please try again.\n";
        }
    }
}

} // namespace runtime
