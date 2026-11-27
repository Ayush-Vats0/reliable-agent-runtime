#include "runtime/event_logger/event_logger.hpp"

#include "runtime/event_logger/event_data_comparison.hpp"
#include "runtime/event_logger/event_timestamp.hpp"

#include <chrono>
#include <exception>
#include <utility>
#include <limits>

namespace runtime
{

EventLogger::EventLogger(
    IEventStorage& storage,
    ICooldownController& cooldown_controller,
    IEventIdProvider& event_id_provider) noexcept
    : storage_(storage),
      cooldown_controller_(cooldown_controller),
      event_id_provider_(event_id_provider)
{
}

PendingEvent EventLogger::createEvent(EventData data)
{
    EventId event_id = event_id_provider_.nextEventId();

    const EventTimestamp timestamp{
        std::chrono::system_clock::now()
    };

    return PendingEvent(
        std::move(event_id),
        timestamp,
        std::move(data));
}

bool EventLogger::isValidEventData(const EventData& data) const noexcept
{
    /*
     * The current EventPayload contains only the three
     * Restriction Registry event alternatives.
     *
     * Therefore, V1 currently accepts restriction events
     * produced by the Restriction Registry.
     *
     * Extend this validation when additional payload
     * alternatives and event producers are introduced.
     */

    if (data.domain != EventDomain::RESTRICTION)
    {
        return false;
    }

    if (data.source != EventSource::RESTRICTION_REGISTRY)
    {
        return false;
    }

    return
        std::holds_alternative<RestrictionRegisteredEvent>(
            data.payload)
        ||
        std::holds_alternative<RestrictionReleasedEvent>(
            data.payload)
        ||
        std::holds_alternative<RestrictionExpiredEvent>(
            data.payload);
}

EventSubmissionResult EventLogger::submit(
    const PendingEvent& event)
{
    if (!isValidEventData(event.getData()))
    {
        return EventSubmissionResult{
            EventSubmissionStatus::INVALID_EVENT
        };
    }

    const std::string event_id{
        event.getEventId().getValue()
    };

    const auto existing_entry = entries_.find(event_id);

    if (existing_entry != entries_.end())
    {
        const EventLoggerEntry& entry =
            existing_entry->second;

        if (!pendingEventContentEquals(
                entry.getEvent(),
                event))
        {
            return EventSubmissionResult{
                EventSubmissionStatus::EVENT_ID_CONFLICT
            };
        }

        if (entry.getState()
            == EventLoggerEntryState::APPENDED)
        {
            return EventSubmissionResult{
                EventSubmissionStatus::ALREADY_APPENDED
            };
        }

        return EventSubmissionResult{
            EventSubmissionStatus::ALREADY_QUEUED
        };
    }

    /*
     * First insert the canonical entry.
     *
     * try_emplace constructs the entry in-place and does
     * not require EventLoggerEntry to be assignable.
     */

    decltype(entries_)::iterator inserted_entry;

    try
    {
        const auto insertion_result =
            entries_.try_emplace(event_id, event);

        if (!insertion_result.second)
        {
            /*
             * Defensive handling: the ID appeared between
             * the preceding lookup and insertion.
             *
             * EventLogger is currently single-threaded,
             * so this should not occur in V1.
             */

            const EventLoggerEntry& entry =
                insertion_result.first->second;

            if (!pendingEventContentEquals(
                    entry.getEvent(),
                    event))
            {
                return EventSubmissionResult{
                    EventSubmissionStatus::EVENT_ID_CONFLICT
                };
            }

            if (entry.getState()
                == EventLoggerEntryState::APPENDED)
            {
                return EventSubmissionResult{
                    EventSubmissionStatus::ALREADY_APPENDED
                };
            }

            return EventSubmissionResult{
                EventSubmissionStatus::ALREADY_QUEUED
            };
        }

        inserted_entry = insertion_result.first;
    }
    catch (...)
    {
        /*
         * The map insertion did not complete.
         * No FIFO entry has been added.
         */

        return EventSubmissionResult{
            EventSubmissionStatus::SUBMISSION_FAILED
        };
    }

    /*
     * Now add the Event ID to the FIFO.
     *
     * If this allocation fails, erase the entry inserted
     * above so the event is not partially accepted.
     */

    try
    {
        pending_fifo_.push_back(event_id);
    }
    catch (...)
    {
        entries_.erase(inserted_entry);

        return EventSubmissionResult{
            EventSubmissionStatus::SUBMISSION_FAILED
        };
    }

    return EventSubmissionResult{
        EventSubmissionStatus::QUEUED
    };
}

EventCompletionStatus EventLogger::getCompletionStatus(
    const EventId& event_id) const
{
    const auto entry_iterator =
        entries_.find(event_id.getValue());

    if (entry_iterator == entries_.end())
    {
        return EventCompletionStatus::NOT_FOUND;
    }

    switch (entry_iterator->second.getState())
    {
        case EventLoggerEntryState::QUEUED:
        case EventLoggerEntryState::APPENDING:
        {
            return EventCompletionStatus::PENDING;
        }

        case EventLoggerEntryState::OUTCOME_UNKNOWN:
        {
            return EventCompletionStatus::OUTCOME_UNKNOWN;
        }

        case EventLoggerEntryState::APPENDED:
        {
            return EventCompletionStatus::APPENDED;
        }

        case EventLoggerEntryState::CONFLICT_BLOCKED:
        {
            /*
             * Conservative mapping: the event is not
             * confirmed appended and cannot progress.
             *
             * This public completion status must not be
             * used for internal state-transition decisions.
             */

            return EventCompletionStatus::OUTCOME_UNKNOWN;
        }
    }

    return EventCompletionStatus::OUTCOME_UNKNOWN;
}

EventAppendAttemptResult EventLogger::processNext(
    MonotonicTimePoint now)
{
    if (pending_fifo_.empty())
    {
        return EventAppendAttemptResult{
            EventAppendAttemptStatus::NO_PENDING_EVENT
        };
    }

    const std::string& head_event_id =
        pending_fifo_.front();

    auto entry_iterator =
        entries_.find(head_event_id);

    if (entry_iterator == entries_.end())
    {
        // Internal FIFO/index inconsistency.
        return EventAppendAttemptResult{
            EventAppendAttemptStatus::HEAD_UNRESOLVED
        };
    }

    EventLoggerEntry& entry =
        entry_iterator->second;

    switch (entry.getState())
    {
        case EventLoggerEntryState::APPENDED:
        case EventLoggerEntryState::APPENDING:
        case EventLoggerEntryState::OUTCOME_UNKNOWN:
        case EventLoggerEntryState::CONFLICT_BLOCKED:
        {
            /*
             * These states must not be processed
             * as a fresh append.
             */

            return EventAppendAttemptResult{
                EventAppendAttemptStatus::HEAD_UNRESOLVED
            };
        }

        case EventLoggerEntryState::QUEUED:
            break;
    }

    if (!cooldown_controller_.isAttemptPermitted(now))
    {
        entry.setLastAttemptStatus(
            EventAppendAttemptStatus::REJECTED_COOLDOWN);

        return EventAppendAttemptResult{
            EventAppendAttemptStatus::REJECTED_COOLDOWN
        };
    }

    if (sequence_exhausted_)
    {
        entry.setLastAttemptStatus(
            EventAppendAttemptStatus::SEQUENCE_EXHAUSTED);

        return EventAppendAttemptResult{
            EventAppendAttemptStatus::SEQUENCE_EXHAUSTED
        };
    }

    if (!entry.hasCandidateRecord())
    {
        entry.ensureCandidateRecord(
            next_append_sequence_);
    }

    const EventRecord* candidate_ptr =
        entry.getCandidateRecord();

    if (candidate_ptr == nullptr)
    {
        entry.setState(
            EventLoggerEntryState::QUEUED);

        return EventAppendAttemptResult{
            EventAppendAttemptStatus::HEAD_UNRESOLVED
        };
    }

    const EventRecord& candidate =
        *candidate_ptr;

    entry.setState(
        EventLoggerEntryState::APPENDING);

    StorageAppendResult append_result{
        StorageAppendStatus::OUTCOME_UNKNOWN
    };

    try
    {
        append_result = storage_.append(candidate);
    }
    catch (...)
    {
        /*
         * An exception does not prove that storage
         * failed to commit.
         */

        entry.setState(
            EventLoggerEntryState::OUTCOME_UNKNOWN);

        entry.setLastAttemptStatus(
            EventAppendAttemptStatus::OUTCOME_UNKNOWN);

        return EventAppendAttemptResult{
            EventAppendAttemptStatus::OUTCOME_UNKNOWN
        };
    }

    switch (append_result.status)
    {
        case StorageAppendStatus::COMMITTED:
        case StorageAppendStatus::ALREADY_COMMITTED:
        {
            if (!append_result.stored_sequence.has_value())
            {
                /*
                 * Storage reported success, but the
                 * authoritative sequence is unavailable.
                 *
                 * The event may already be committed.
                 * Reconciliation must query storage.
                 */

                entry.setState(
                    EventLoggerEntryState::OUTCOME_UNKNOWN);

                entry.setLastAttemptStatus(
                    EventAppendAttemptStatus::OUTCOME_UNKNOWN);

                return EventAppendAttemptResult{
                    EventAppendAttemptStatus::OUTCOME_UNKNOWN
                };
            }

            const std::uint64_t stored_sequence =
                append_result.stored_sequence.value();

            if (append_result.status
                    == StorageAppendStatus::COMMITTED
                &&
                stored_sequence
                    != candidate.getAppendSequence())
            {
                /*
                 * Storage reported a new commit with a
                 * sequence different from our candidate.
                 *
                 * The event may have been committed.
                 * Reconcile instead of treating this
                 * as a confirmed non-commit.
                 */

                entry.setState(
                    EventLoggerEntryState::OUTCOME_UNKNOWN);

                entry.setLastAttemptStatus(
                    EventAppendAttemptStatus::OUTCOME_UNKNOWN);

                return EventAppendAttemptResult{
                    EventAppendAttemptStatus::OUTCOME_UNKNOWN
                };
            }

            /*
             * Advance sequence policy using the
             * confirmed stored sequence.
             */

            if (stored_sequence
                == std::numeric_limits<std::uint64_t>::max())
            {
                sequence_exhausted_ = true;
            }
            else
            {
                const std::uint64_t following_sequence =
                    stored_sequence + 1;

                if (following_sequence
                    > next_append_sequence_)
                {
                    next_append_sequence_ =
                        following_sequence;
                }
            }

            entry.setState(
                EventLoggerEntryState::APPENDED);

            entry.setLastAttemptStatus(
                EventAppendAttemptStatus::APPENDED);

            pending_fifo_.pop_front();

            return EventAppendAttemptResult{
                EventAppendAttemptStatus::APPENDED
            };
        }

        case StorageAppendStatus::DEFINITELY_NOT_COMMITTED:
        {
            entry.setState(
                EventLoggerEntryState::QUEUED);

            entry.setLastAttemptStatus(
                EventAppendAttemptStatus::APPEND_FAILED);

            cooldown_controller_.activate(now);

            /*
             * Keep the FIFO head and its candidate record.
             */

            return EventAppendAttemptResult{
                EventAppendAttemptStatus::APPEND_FAILED
            };
        }

        case StorageAppendStatus::OUTCOME_UNKNOWN:
        {
            entry.setState(
                EventLoggerEntryState::OUTCOME_UNKNOWN);

            entry.setLastAttemptStatus(
                EventAppendAttemptStatus::OUTCOME_UNKNOWN);

            /*
             * Keep the FIFO head and candidate sequence.
             */

            return EventAppendAttemptResult{
                EventAppendAttemptStatus::OUTCOME_UNKNOWN
            };
        }

        case StorageAppendStatus::EVENT_ID_CONFLICT:
        {
            entry.setState(
                EventLoggerEntryState::CONFLICT_BLOCKED);

            entry.setLastAttemptStatus(
                EventAppendAttemptStatus::EVENT_ID_CONFLICT);

            return EventAppendAttemptResult{
                EventAppendAttemptStatus::EVENT_ID_CONFLICT
            };
        }

        case StorageAppendStatus::SEQUENCE_CONFLICT:
        {
            entry.setState(
                EventLoggerEntryState::CONFLICT_BLOCKED);

            entry.setLastAttemptStatus(
                EventAppendAttemptStatus::SEQUENCE_CONFLICT);

            return EventAppendAttemptResult{
                EventAppendAttemptStatus::SEQUENCE_CONFLICT
            };
        }

        case StorageAppendStatus::INVALID_RECORD:
        {
            entry.setState(
                EventLoggerEntryState::CONFLICT_BLOCKED);

            entry.setLastAttemptStatus(
                EventAppendAttemptStatus::INVALID_EVENT);

            return EventAppendAttemptResult{
                EventAppendAttemptStatus::INVALID_EVENT
            };
        }
    }

    /*
     * Defensive fallback for an unexpected result.
     */

    entry.setState(
        EventLoggerEntryState::OUTCOME_UNKNOWN);

    entry.setLastAttemptStatus(
        EventAppendAttemptStatus::OUTCOME_UNKNOWN);

    return EventAppendAttemptResult{
        EventAppendAttemptStatus::OUTCOME_UNKNOWN
    };
}

void EventLogger::synchronizeSequenceAfterCommit(
    std::uint64_t stored_sequence) noexcept
{
    const std::uint64_t maximum_sequence =
        std::numeric_limits<std::uint64_t>::max();

    if (stored_sequence == maximum_sequence)
    {
        sequence_exhausted_ = true;
        return;
    }

    if (!sequence_exhausted_
        && next_append_sequence_ <= stored_sequence)
    {
        next_append_sequence_ =
            stored_sequence + 1;
    }
}

EventReconciliationResult EventLogger::reconcileHead()
{
    if (pending_fifo_.empty())
    {
        return EventReconciliationResult{
            EventReconciliationStatus::NO_PENDING_EVENT
        };
    }

    const std::string& head_id =
        pending_fifo_.front();

    auto entry_it =
        entries_.find(head_id);

    if (entry_it == entries_.end())
    {
        return EventReconciliationResult{
            EventReconciliationStatus::LOGGER_STATE_ERROR
        };
    }

    EventLoggerEntry& entry =
        entry_it->second;

    /*
     * Reconciliation is permitted only for the exact
     * internal OUTCOME_UNKNOWN state.
     *
     * Do not use getCompletionStatus() here because
     * CONFLICT_BLOCKED is conservatively mapped to
     * OUTCOME_UNKNOWN for external status reporting.
     */

    if (entry.getState()
        != EventLoggerEntryState::OUTCOME_UNKNOWN)
    {
        return EventReconciliationResult{
            EventReconciliationStatus::HEAD_NOT_UNRESOLVED
        };
    }

    /*
     * The unresolved event must retain its candidate
     * record so its event identity and sequence remain
     * stable across retries and reconciliation.
     */

    const EventRecord* candidate_ptr =
        entry.getCandidateRecord();

    if (candidate_ptr == nullptr)
    {
        return EventReconciliationResult{
            EventReconciliationStatus::LOGGER_STATE_ERROR
        };
    }

    /*
     * Query storage using the expected PendingEvent.
     *
     * Storage query exceptions are treated as UNKNOWN.
     */

    const StoredEventQueryResult query_result =
        [this, &entry]() -> StoredEventQueryResult
        {
            try
            {
                return storage_.query(
                    entry.getEvent());
            }
            catch (...)
            {
                return StoredEventQueryResult{
                    StoredEventStatus::UNKNOWN
                };
            }
        }();

    switch (query_result.status)
    {
        case StoredEventStatus::PRESENT_MATCHING:
        {
            if (!query_result.record.has_value())
            {
                return EventReconciliationResult{
                    EventReconciliationStatus::OUTCOME_UNKNOWN
                };
            }

            const EventRecord& stored_record =
                *query_result.record;

            /*
             * Verify the stored event content against
             * the canonical PendingEvent.
             */

            if (!pendingEventContentEquals(
                    entry.getEvent(),
                    stored_record.getEvent()))
            {
                entry.setState(
                    EventLoggerEntryState::CONFLICT_BLOCKED);

                entry.setLastAttemptStatus(
                    EventAppendAttemptStatus::EVENT_ID_CONFLICT);

                return EventReconciliationResult{
                    EventReconciliationStatus::EVENT_ID_CONFLICT
                };
            }

            const std::uint64_t stored_sequence =
                stored_record.getAppendSequence();

            /*
             * Storage is authoritative for the
             * committed sequence.
             */

            synchronizeSequenceAfterCommit(
                stored_sequence);

            entry.setState(
                EventLoggerEntryState::APPENDED);

            entry.setLastAttemptStatus(
                EventAppendAttemptStatus::APPENDED);

            entry.clearCandidateRecord();

            pending_fifo_.pop_front();

            return EventReconciliationResult{
                EventReconciliationStatus::RECONCILED_APPENDED,
                stored_sequence
            };
        }

        case StoredEventStatus::PRESENT_CONFLICTING:
        {
            if (!query_result.record.has_value())
            {
                return EventReconciliationResult{
                    EventReconciliationStatus::OUTCOME_UNKNOWN
                };
            }

            entry.setState(
                EventLoggerEntryState::CONFLICT_BLOCKED);

            entry.setLastAttemptStatus(
                EventAppendAttemptStatus::EVENT_ID_CONFLICT);

            return EventReconciliationResult{
                EventReconciliationStatus::EVENT_ID_CONFLICT
            };
        }

        case StoredEventStatus::ABSENT:
        {
            /*
             * Storage confirms that the event is absent.
             *
             * Requeue the same event and retain the
             * same candidate record and sequence.
             *
             * Do not append during reconciliation.
             * The next explicit processNext() call
             * performs the retry.
             */

            entry.setState(
                EventLoggerEntryState::QUEUED);

            return EventReconciliationResult{
                EventReconciliationStatus::REQUEUED
            };
        }

        case StoredEventStatus::UNKNOWN:
        {
            /*
             * Keep the entry unresolved and retain
             * the FIFO head and candidate record.
             */

            return EventReconciliationResult{
                EventReconciliationStatus::OUTCOME_UNKNOWN
            };
        }
    }

    /*
     * Defensive fallback for an unexpected query result.
     */

    return EventReconciliationResult{
        EventReconciliationStatus::OUTCOME_UNKNOWN
    };
}

} // namespace runtime

