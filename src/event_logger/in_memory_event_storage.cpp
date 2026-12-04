#include "runtime/event_logger/in_memory_event_storage.hpp"
#include "runtime/event_logger/event_data_comparison.hpp"

#include <cstdint>
#include <string>
#include <utility>

namespace runtime
{

StorageAppendResult InMemoryEventStorage::append(const EventRecord& candidate)
{
    const PendingEvent& pending_event = candidate.getEvent();
    const std::string& event_id = pending_event.getEventId().getValue();

    const std::uint64_t candidate_sequence = candidate.getAppendSequence();

    // Defensive validation.
    // EventRecord's constructor already enforces this invariant.
    if (candidate_sequence == 0)
    {
        return StorageAppendResult{StorageAppendStatus::INVALID_RECORD};
    }

    // 1. Check Event ID uniqueness and idempotency.
    const auto existing_event = event_id_to_index_.find(event_id);

    if (existing_event != event_id_to_index_.end())
    {
        const EventRecord& stored_record = records_[existing_event->second];

        const PendingEvent& stored_event = stored_record.getEvent();

        if (pendingEventContentEquals(stored_event, pending_event))
        {
            return StorageAppendResult{StorageAppendStatus::ALREADY_COMMITTED, stored_record.getAppendSequence()};
        }

        return StorageAppendResult{StorageAppendStatus::EVENT_ID_CONFLICT};
    }

    // 2. Check append sequence uniqueness.
    // V1 intentionally uses a linear scan.
    for (const EventRecord& stored_record : records_)
    {
        if (stored_record.getAppendSequence() == candidate_sequence)
        {
            return StorageAppendResult{StorageAppendStatus::SEQUENCE_CONFLICT};
        }
    }

    // 3. Prepare and commit the record and index.
    //
    // If index insertion fails after the vector insertion,
    // remove the vector entry to preserve the strong
    // exception guarantee.
    bool record_added = false;

    try
    {
        records_.push_back(candidate);
        record_added = true;

        const auto insertion_result = event_id_to_index_.emplace(event_id, records_.size() - 1);

        if (!insertion_result.second)
        {
            // Defensive handling: an Event ID appeared
            // unexpectedly between lookup and insertion.
            records_.pop_back();

            return StorageAppendResult{StorageAppendStatus::EVENT_ID_CONFLICT};
        }
    }
    catch (...)
    {
        if (record_added)
        {
            records_.pop_back();
        }

        return StorageAppendResult{StorageAppendStatus::DEFINITELY_NOT_COMMITTED};
    }

    // Both the record and index are now committed.
    return StorageAppendResult{StorageAppendStatus::COMMITTED, candidate_sequence};
}

StoredEventQueryResult InMemoryEventStorage::query(const PendingEvent& expected_event) const
{
    const std::string& event_id = expected_event.getEventId().getValue();

    const auto existing_event = event_id_to_index_.find(event_id);

    if (existing_event == event_id_to_index_.end())
    {
        // In-memory storage is authoritative for its
        // current contents.
        return StoredEventQueryResult{StoredEventStatus::ABSENT};
    }

    const EventRecord& stored_record = records_[existing_event->second];

    const PendingEvent& stored_event = stored_record.getEvent();

    if (pendingEventContentEquals(stored_event, expected_event))
    {
        return StoredEventQueryResult{StoredEventStatus::PRESENT_MATCHING, stored_record};
    }

    return StoredEventQueryResult{StoredEventStatus::PRESENT_CONFLICTING, stored_record};
}


EventHistorySnapshot InMemoryEventStorage::getSnapshot() const
{
    return records_;
}

} // namespace runtime
