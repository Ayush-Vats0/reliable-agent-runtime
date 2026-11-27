#ifndef EVENT_RESULTS_HPP
#define EVENT_RESULTS_HPP

#include "runtime/event_logger/event_statuses.hpp"
#include "runtime/event_logger/event_record.hpp"

#include <cstdint>
#include <optional>
#include <vector>
#include <utility>

namespace runtime
{

struct EventSubmissionResult
{
    EventSubmissionStatus status;

    explicit EventSubmissionResult(EventSubmissionStatus submission_status) : status(submission_status)
    {
    }
};

struct EventAppendAttemptResult
{
    EventAppendAttemptStatus status;

    explicit EventAppendAttemptResult(EventAppendAttemptStatus attempt_status) : status(attempt_status)
    {
    }
};

struct StorageAppendResult
{
    StorageAppendStatus status;
    std::optional<std::uint64_t> stored_sequence;

    StorageAppendResult(StorageAppendStatus append_status, std::optional<std::uint64_t> sequence = std::nullopt) : status(append_status), stored_sequence(sequence)
    {
    }
};

struct StoredEventQueryResult
{
    StoredEventStatus status;
    std::optional<EventRecord> record;

    StoredEventQueryResult(StoredEventStatus query_status, std::optional<EventRecord> stored_record = std::nullopt)
       : status(query_status), record(std::move(stored_record))
    {
    }
};

struct EventReconciliationResult
{
    EventReconciliationStatus status;

    std::optional<std::uint64_t> stored_sequence;

    EventReconciliationResult(EventReconciliationStatus reconciliation_status, std::optional<std::uint64_t> sequence = std::nullopt)
        : status(reconciliation_status), stored_sequence(sequence)
    {
    }
};

using EventHistorySnapshot = std::vector<EventRecord>;

} // namespace runtime

#endif // EVENT_RESULTS_HPP
