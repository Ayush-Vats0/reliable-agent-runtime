#include "test_runner.hpp"
#include "runtime/event_logger/event_logger.hpp"
#include "runtime/event_logger/in_memory_event_storage.hpp"
#include "runtime/event_logger/global_cooldown_controller.hpp"
#include "runtime/event_logger/event_log_viewer_session.hpp"
#include "runtime/event_logger/live_event_log_view.hpp"
#include "runtime/event_logger/historical_event_records_view.hpp"
#include "runtime/restriction_registry/restriction_registered_event.hpp"
#include "runtime/operation/operation_id.hpp"
#include "runtime/operation/attempt_id.hpp"
#include "runtime/event_logger/event_data_comparison.hpp"
#include "runtime/event_logger/event_storage.hpp"
#include <memory>
#include <chrono>
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

namespace
{

class SequentialEventIdProvider final : public runtime::IEventIdProvider
{
private:
    std::uint64_t next_id_{1};

public:
    runtime::EventId nextEventId() override
    {
        return runtime::EventId{
            "event-" + std::to_string(next_id_++)
        };
    }
};

runtime::EventData makeRestrictionEventData(
    const std::string& restriction_id,
    std::uint64_t version = 1)
{
    return runtime::EventData{
        runtime::EventDomain::RESTRICTION,
        runtime::EventSource::RESTRICTION_REGISTRY,
        runtime::EventPayload{
            runtime::RestrictionRegisteredEvent{
                runtime::RestrictionId{restriction_id},
                runtime::RestrictionType::COOLDOWN,
                runtime::RestrictionStatus::ACTIVE,
                version,
                std::nullopt,
                "Behavioral test"
            }
        }
    };
}

runtime::EventData makeRuntimeEventData()
{
    return runtime::EventData{
        runtime::EventDomain::RUNTIME,
        runtime::EventSource::RUNTIME_CONTROLLER,
        runtime::EventPayload{
            runtime::ExecutionAuthorizationIntentEvent{
                runtime::OperationId{"operation-1"},
                runtime::AttemptId{"attempt-1"},
                1
            }
        }
    };
}

class CommitThenLoseResponseStorage final : public runtime::IEventStorage
{
private:
    std::unique_ptr<runtime::EventRecord> committed_record_;

    std::size_t append_calls_{0};
    mutable std::size_t query_calls_{0};

public:
    runtime::StorageAppendResult append(const runtime::EventRecord& candidate) override
    {
        ++append_calls_;

        // Simulate a successful commit whose response is lost.
        if (!committed_record_)
        {
            committed_record_ = std::make_unique<runtime::EventRecord>(candidate);
        }

        return runtime::StorageAppendResult{runtime::StorageAppendStatus::OUTCOME_UNKNOWN};
    }

    runtime::StoredEventQueryResult query(const runtime::PendingEvent& expected_event) const override
    {
        ++query_calls_;

        if (!committed_record_)
        {
            return runtime::StoredEventQueryResult{runtime::StoredEventStatus::ABSENT};
        }

        if (runtime::pendingEventContentEquals(
                committed_record_->getEvent(),
                expected_event))
        {
            return runtime::StoredEventQueryResult{
                runtime::StoredEventStatus::PRESENT_MATCHING,
                *committed_record_
            };
        }

        return runtime::StoredEventQueryResult{
            runtime::StoredEventStatus::PRESENT_CONFLICTING,
            *committed_record_
        };
    }

    std::size_t appendCalls() const noexcept
    {
        return append_calls_;
    }

    std::size_t queryCalls() const noexcept
    {
        return query_calls_;
    }
};

class UnknownQueryStorage final : public runtime::IEventStorage
{
private:
    std::size_t append_calls_{0};

    mutable std::size_t query_calls_{0};

    std::string appended_event_id_;
    std::uint64_t candidate_sequence_{0};

    mutable std::vector<std::string> queried_event_ids_;

public:
    runtime::StorageAppendResult append(const runtime::EventRecord& candidate) override
    {
        ++append_calls_;

        appended_event_id_ = candidate.getEvent().getEventId().getValue();

        candidate_sequence_ = candidate.getAppendSequence();

        return runtime::StorageAppendResult{
            runtime::StorageAppendStatus::OUTCOME_UNKNOWN};
    }

    runtime::StoredEventQueryResult query(const runtime::PendingEvent& expected_event) const override
    {
        ++query_calls_;

        queried_event_ids_.push_back(expected_event.getEventId().getValue());

        return runtime::StoredEventQueryResult{
            runtime::StoredEventStatus::UNKNOWN
        };
    }

    std::size_t appendCalls() const noexcept
    {
        return append_calls_;
    }

    std::size_t queryCalls() const noexcept
    {
        return query_calls_;
    }

    const std::string& appendedEventId() const noexcept
    {
        return appended_event_id_;
    }

    std::uint64_t candidateSequence() const noexcept
    {
        return candidate_sequence_;
    }

    const std::vector<std::string>& queriedEventIds() const noexcept
    {
        return queried_event_ids_;
    }
};

class ConflictingRecordStorage final : public runtime::IEventStorage
{
private:
    std::size_t append_calls_{0};
    mutable std::size_t query_calls_{0};

public:
    runtime::StorageAppendResult append(const runtime::EventRecord& candidate) override
    {
        ++append_calls_;

        return runtime::StorageAppendResult{runtime::StorageAppendStatus::OUTCOME_UNKNOWN};
    }

    runtime::StoredEventQueryResult query(const runtime::PendingEvent& expected_event) const override
    {
        ++query_calls_;

        // Same Event ID and timestamp, but different event content.
        runtime::PendingEvent conflicting_event{
            expected_event.getEventId(),
            expected_event.getTimestamp(),
            runtime::EventData{
                runtime::EventDomain::RESTRICTION,
                runtime::EventSource::RESTRICTION_REGISTRY,
                runtime::EventPayload{
                    runtime::RestrictionRegisteredEvent{
                        runtime::RestrictionId{"different-restriction"},
                        runtime::RestrictionType::COOLDOWN,
                        runtime::RestrictionStatus::ACTIVE,
                        1,
                        std::nullopt,
                        "Conflicting test record"
                    }
                }
            }
        };

        runtime::EventRecord conflicting_record{
            std::move(conflicting_event),
            1
        };

        return runtime::StoredEventQueryResult{
            runtime::StoredEventStatus::PRESENT_CONFLICTING,
            std::move(conflicting_record)
        };
    }

    std::size_t appendCalls() const noexcept
    {
        return append_calls_;
    }

    std::size_t queryCalls() const noexcept
    {
        return query_calls_;
    }
};

class ConfirmedNonCommitThenCommitStorage final
    : public runtime::IEventStorage
{
private:
    std::size_t append_calls_{0};

    std::string first_event_id_;
    std::string second_event_id_;

    std::uint64_t first_candidate_sequence_{0};
    std::uint64_t second_candidate_sequence_{0};

public:
    runtime::StorageAppendResult append(
        const runtime::EventRecord& candidate) override
    {
        ++append_calls_;

        const std::string event_id = candidate.getEvent().getEventId().getValue();

        const std::uint64_t sequence = candidate.getAppendSequence();

        if (append_calls_ == 1)
        {
            first_event_id_ = event_id;
            first_candidate_sequence_ = sequence;

            return runtime::StorageAppendResult{
                runtime::StorageAppendStatus::DEFINITELY_NOT_COMMITTED
            };
        }

        if (append_calls_ == 2)
        {
            second_event_id_ = event_id;
            second_candidate_sequence_ = sequence;

            return runtime::StorageAppendResult{
                runtime::StorageAppendStatus::COMMITTED,
                sequence
            };
        }

        return runtime::StorageAppendResult{
            runtime::StorageAppendStatus::OUTCOME_UNKNOWN};
    }

    runtime::StoredEventQueryResult query(const runtime::PendingEvent&) const override
    {
        return runtime::StoredEventQueryResult{
            runtime::StoredEventStatus::ABSENT
        };
    }

    std::size_t appendCalls() const noexcept
    {
        return append_calls_;
    }

    const std::string& firstEventId() const noexcept
    {
        return first_event_id_;
    }

    const std::string& secondEventId() const noexcept
    {
        return second_event_id_;
    }

    std::uint64_t firstCandidateSequence() const noexcept
    {
        return first_candidate_sequence_;
    }

    std::uint64_t secondCandidateSequence() const noexcept
    {
        return second_candidate_sequence_;
    }
};

} // namespace


RELIABLE_AGENT_RUNTIME_TEST_CASE(event_submission_validation_and_idempotency)
{
    using namespace runtime;

    InMemoryEventStorage storage;

    GlobalCooldownController cooldown{
        std::chrono::seconds{0}
    };

    SequentialEventIdProvider id_provider;

    EventLogger logger{
        storage,
        cooldown,
        id_provider
    };

    // A valid event must be accepted.
    PendingEvent event = logger.createEvent(makeRestrictionEventData("restriction-1"));

    const auto first_submission = logger.submit(event);

    RELIABLE_AGENT_RUNTIME_REQUIRE(first_submission.status == EventSubmissionStatus::QUEUED);

    // Submitting identical content must not queue it again.
    const auto duplicate_submission = logger.submit(event);

    RELIABLE_AGENT_RUNTIME_REQUIRE(duplicate_submission.status == EventSubmissionStatus::ALREADY_QUEUED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(logger.getCompletionStatus(event.getEventId()) == EventCompletionStatus::PENDING);

    // Same Event ID with different content must be rejected.
    PendingEvent conflicting_event{
        event.getEventId(),
        event.getTimestamp(),
        makeRestrictionEventData("restriction-different")
    };

    const auto conflict_submission = logger.submit(conflicting_event);

    RELIABLE_AGENT_RUNTIME_REQUIRE(conflict_submission.status == EventSubmissionStatus::EVENT_ID_CONFLICT);

    // Unsupported domain/source/payload combination must be rejected.
    PendingEvent invalid_event{
        EventId{"invalid-event"},
        EventTimestamp{},
        EventData{
            EventDomain::EXECUTION,
            EventSource::ACTION_EXECUTOR,
            EventPayload{
                RestrictionRegisteredEvent{
                    RestrictionId{"restriction-invalid"},
                    RestrictionType::COOLDOWN,
                    RestrictionStatus::ACTIVE,
                    1,
                    std::nullopt,
                    "Invalid event"
                }
            }
        }
    };

    const auto invalid_submission = logger.submit(invalid_event);

    RELIABLE_AGENT_RUNTIME_REQUIRE(invalid_submission.status == EventSubmissionStatus::INVALID_EVENT);
}


RELIABLE_AGENT_RUNTIME_TEST_CASE(event_fifo_processing_and_append_sequence)
{
    using namespace runtime;

    InMemoryEventStorage storage;

    GlobalCooldownController cooldown{
        std::chrono::seconds{0}
    };

    SequentialEventIdProvider id_provider;

    EventLogger logger{
        storage,
        cooldown,
        id_provider
    };

    PendingEvent first_event = logger.createEvent(
        makeRestrictionEventData("restriction-1")
    );

    PendingEvent second_event = logger.createEvent(
        makeRestrictionEventData("restriction-2")
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(logger.submit(first_event).status == EventSubmissionStatus::QUEUED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(logger.submit(second_event).status == EventSubmissionStatus::QUEUED);

    const MonotonicTimePoint now{};

    // First processing must append the FIFO head.
    RELIABLE_AGENT_RUNTIME_REQUIRE(logger.processNext(now).status == EventAppendAttemptStatus::APPENDED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(logger.getCompletionStatus(first_event.getEventId()) == EventCompletionStatus::APPENDED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(logger.getCompletionStatus(second_event.getEventId()) == EventCompletionStatus::PENDING);

    // Second processing must append the next event.
    RELIABLE_AGENT_RUNTIME_REQUIRE(logger.processNext(now).status == EventAppendAttemptStatus::APPENDED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(logger.getCompletionStatus(second_event.getEventId()) == EventCompletionStatus::APPENDED);

    const EventHistorySnapshot history = storage.getSnapshot();

    RELIABLE_AGENT_RUNTIME_REQUIRE(history.size() == 2);

    // Verify FIFO order.
    RELIABLE_AGENT_RUNTIME_REQUIRE(history[0].getEvent().getEventId() == first_event.getEventId());

    RELIABLE_AGENT_RUNTIME_REQUIRE(history[1].getEvent().getEventId() == second_event.getEventId());

    // Verify monotonically increasing append sequences.
    RELIABLE_AGENT_RUNTIME_REQUIRE(history[0].getAppendSequence() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(history[1].getAppendSequence() == 2);

    // No further event should be available.
    RELIABLE_AGENT_RUNTIME_REQUIRE(logger.processNext(now).status == EventAppendAttemptStatus::NO_PENDING_EVENT);

    // Re-submission after append must be recognized.
    RELIABLE_AGENT_RUNTIME_REQUIRE(logger.submit(first_event).status == EventSubmissionStatus::ALREADY_APPENDED);
}


RELIABLE_AGENT_RUNTIME_TEST_CASE(event_history_views_and_terminal_viewer)
{
    using namespace runtime;

    InMemoryEventStorage storage;

    GlobalCooldownController cooldown{
        std::chrono::seconds{0}
    };

    SequentialEventIdProvider id_provider;

    EventLogger logger{
        storage,
        cooldown,
        id_provider
    };

    LiveEventLogView live_view{storage};

    // Initially, no records are committed.
    RELIABLE_AGENT_RUNTIME_REQUIRE(live_view.getVisibleEvents().empty());

    PendingEvent restriction_event = logger.createEvent(
        makeRestrictionEventData("restriction-1")
    );

    PendingEvent runtime_event = logger.createEvent(
        makeRuntimeEventData()
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(logger.submit(restriction_event).status == EventSubmissionStatus::QUEUED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(logger.submit(runtime_event).status == EventSubmissionStatus::QUEUED);

    const MonotonicTimePoint now{};

    RELIABLE_AGENT_RUNTIME_REQUIRE(logger.processNext(now).status == EventAppendAttemptStatus::APPENDED);

    RELIABLE_AGENT_RUNTIME_REQUIRE(logger.processNext(now).status == EventAppendAttemptStatus::APPENDED);

    // Live view must update only when refreshed.
    RELIABLE_AGENT_RUNTIME_REQUIRE(live_view.getVisibleEvents().empty());

    live_view.refresh();

    RELIABLE_AGENT_RUNTIME_REQUIRE(live_view.getVisibleEvents().size() == 2);

    // Historical view must apply the requested event-type filter.
    HistoricalEventRecordsView historical_view{storage};

    EventHistoryFilter filter;

    filter.event_type = EventType::EXECUTION_AUTHORIZATION_INTENT;

    historical_view.setFilter(filter);

    RELIABLE_AGENT_RUNTIME_REQUIRE(historical_view.getVisibleEvents().size() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(historical_view.getVisibleEvents()[0].getEvent().getEventId() == runtime_event.getEventId());

    // Verify the terminal viewer can display live logs and return to host.
    EventLogViewerSession viewer{storage};

    std::istringstream input{
        "1\n0\n"
    };

    std::ostringstream output;

    viewer.run(input, output);

    const std::string rendered_output = output.str();

    RELIABLE_AGENT_RUNTIME_REQUIRE(rendered_output.find("EVENT LOG VIEWER") != std::string::npos);

    RELIABLE_AGENT_RUNTIME_REQUIRE(rendered_output.find("LIVE LOGS") != std::string::npos);

    RELIABLE_AGENT_RUNTIME_REQUIRE(rendered_output.find("EXECUTION_AUTHORIZATION_INTENT") != std::string::npos);

    RELIABLE_AGENT_RUNTIME_REQUIRE(rendered_output.find("Returning to host application.") != std::string::npos);
}

RELIABLE_AGENT_RUNTIME_TEST_CASE(event_ambiguous_append_reconciles_confirmed_commit)
{
    using namespace runtime;

    CommitThenLoseResponseStorage storage;

    GlobalCooldownController cooldown{
        std::chrono::seconds{0}
    };

    SequentialEventIdProvider id_provider;

    EventLogger logger{
        storage,
        cooldown,
        id_provider
    };

    PendingEvent event = logger.createEvent(makeRestrictionEventData("restriction-ambiguous"));

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        logger.submit(event).status ==
        EventSubmissionStatus::QUEUED
    );

    const MonotonicTimePoint now{};

    // Storage commits the event but reports an uncertain outcome.
    const auto append_result = logger.processNext(now);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        append_result.status ==
        EventAppendAttemptStatus::OUTCOME_UNKNOWN
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        logger.getCompletionStatus(event.getEventId()) ==
        EventCompletionStatus::OUTCOME_UNKNOWN
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.appendCalls() == 1);

    // Reconciliation discovers the matching committed record.
    const auto reconciliation_result = logger.reconcileHead();

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        reconciliation_result.status ==
        EventReconciliationStatus::RECONCILED_APPENDED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(reconciliation_result.stored_sequence.has_value());

    RELIABLE_AGENT_RUNTIME_REQUIRE(reconciliation_result.stored_sequence.value() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.queryCalls() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        logger.getCompletionStatus(event.getEventId()) ==
        EventCompletionStatus::APPENDED
    );

    // The FIFO head must have been removed.
    RELIABLE_AGENT_RUNTIME_REQUIRE(
        logger.processNext(now).status ==
        EventAppendAttemptStatus::NO_PENDING_EVENT
    );

    // No second append must have occurred.
    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.appendCalls() == 1);
}

RELIABLE_AGENT_RUNTIME_TEST_CASE(event_ambiguous_append_unknown_query_retains_unresolved_head)
{
    using namespace runtime;

    UnknownQueryStorage storage;

    GlobalCooldownController cooldown{std::chrono::seconds{0}};

    SequentialEventIdProvider id_provider;

    EventLogger logger{
        storage,
        cooldown,
        id_provider
    };

    PendingEvent event = logger.createEvent(makeRestrictionEventData("restriction-unknown"));

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        logger.submit(event).status ==
        EventSubmissionStatus::QUEUED
    );

    const MonotonicTimePoint now{};

    // First append produces an uncertain outcome.
    const auto append_result = logger.processNext(now);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        append_result.status ==
        EventAppendAttemptStatus::OUTCOME_UNKNOWN
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.appendCalls() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        logger.getCompletionStatus(event.getEventId()) ==
        EventCompletionStatus::OUTCOME_UNKNOWN
    );

    const std::string original_event_id = event.getEventId().getValue();

    const std::uint64_t original_candidate_sequence = storage.candidateSequence();

    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.appendedEventId() == original_event_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(original_candidate_sequence == 1);

    // First reconciliation cannot establish the storage outcome.
    const auto first_reconciliation = logger.reconcileHead();

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        first_reconciliation.status ==
        EventReconciliationStatus::OUTCOME_UNKNOWN
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.queryCalls() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        logger.getCompletionStatus(event.getEventId()) ==
        EventCompletionStatus::OUTCOME_UNKNOWN
    );

    // The unresolved FIFO head must not be processed as a fresh append.
    const auto blocked_processing = logger.processNext(now);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        blocked_processing.status ==
        EventAppendAttemptStatus::HEAD_UNRESOLVED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.appendCalls() == 1);

    // A later reconciliation attempt still cannot establish the outcome.
    const auto second_reconciliation = logger.reconcileHead();

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        second_reconciliation.status ==
        EventReconciliationStatus::OUTCOME_UNKNOWN
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.queryCalls() == 2);

    // Both queries must concern the original event.
    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.queriedEventIds().size() == 2);

    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.queriedEventIds()[0] == original_event_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.queriedEventIds()[1] == original_event_id);

    // No duplicate append and no candidate-sequence change.
    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.appendCalls() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.candidateSequence() == original_candidate_sequence);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        logger.getCompletionStatus(event.getEventId()) ==
        EventCompletionStatus::OUTCOME_UNKNOWN
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        logger.processNext(now).status ==
        EventAppendAttemptStatus::HEAD_UNRESOLVED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.appendCalls() == 1);
}

RELIABLE_AGENT_RUNTIME_TEST_CASE(event_ambiguous_append_detects_conflicting_stored_record)
{
    using namespace runtime;

    ConflictingRecordStorage storage;

    GlobalCooldownController cooldown{
        std::chrono::seconds{0}
    };

    SequentialEventIdProvider id_provider;

    EventLogger logger{
        storage,
        cooldown,
        id_provider
    };

    PendingEvent event = logger.createEvent(makeRestrictionEventData("restriction-original"));

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        logger.submit(event).status ==
        EventSubmissionStatus::QUEUED
    );

    const MonotonicTimePoint now{};

    // Append outcome is uncertain.
    const auto append_result = logger.processNext(now);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        append_result.status ==
        EventAppendAttemptStatus::OUTCOME_UNKNOWN
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.appendCalls() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        logger.getCompletionStatus(event.getEventId()) ==
        EventCompletionStatus::OUTCOME_UNKNOWN);

    // Storage identifies a conflicting record.
    const auto reconciliation_result = logger.reconcileHead();

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        reconciliation_result.status ==
        EventReconciliationStatus::EVENT_ID_CONFLICT
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.queryCalls() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        logger.getCompletionStatus(event.getEventId()) ==
        EventCompletionStatus::TERMINAL_FAILURE
    );

    // A conflict-blocked FIFO head must not be appended again.
    const auto blocked_processing = logger.processNext(now);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        blocked_processing.status ==
        EventAppendAttemptStatus::HEAD_UNRESOLVED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.appendCalls() == 1);

    // Further reconciliation must not silently clear the conflict.
    const auto second_reconciliation = logger.reconcileHead();

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        second_reconciliation.status ==
        EventReconciliationStatus::HEAD_NOT_UNRESOLVED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.queryCalls() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        logger.getCompletionStatus(event.getEventId()) ==
        EventCompletionStatus::TERMINAL_FAILURE
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.appendCalls() == 1);
}

RELIABLE_AGENT_RUNTIME_TEST_CASE(event_confirmed_non_commit_retries_same_candidate_after_cooldown)
{
    using namespace runtime;

    ConfirmedNonCommitThenCommitStorage storage;

    GlobalCooldownController cooldown{std::chrono::seconds{10}};

    SequentialEventIdProvider id_provider;

    EventLogger logger{
        storage,
        cooldown,
        id_provider
    };

    PendingEvent event = logger.createEvent(makeRestrictionEventData("restriction-confirmed-non-commit"));

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        logger.submit(event).status ==
        EventSubmissionStatus::QUEUED
    );

    const MonotonicTimePoint initial_time{};

    // First attempt: storage confirms that no commit occurred.
    const auto first_attempt = logger.processNext(initial_time);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        first_attempt.status ==
        EventAppendAttemptStatus::APPEND_FAILED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.appendCalls() == 1);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        logger.getCompletionStatus(event.getEventId()) ==
        EventCompletionStatus::PENDING
    );

    const std::string original_event_id = event.getEventId().getValue();

    const std::uint64_t original_candidate_sequence = storage.firstCandidateSequence();

    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.firstEventId() == original_event_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(original_candidate_sequence == 1);

    // Immediate retry must be rejected by the cooldown.
    const auto premature_retry = logger.processNext(initial_time);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        premature_retry.status ==
        EventAppendAttemptStatus::REJECTED_COOLDOWN
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.appendCalls() == 1);

    // Retry exactly at the cooldown deadline.
    const MonotonicTimePoint retry_time = initial_time + std::chrono::seconds{10};

    const auto successful_retry = logger.processNext(retry_time);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        successful_retry.status ==
        EventAppendAttemptStatus::APPENDED
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.appendCalls() == 2);

    // The retry must preserve Event ID and candidate sequence.
    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.secondEventId() == original_event_id);

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        storage.secondCandidateSequence() ==
        original_candidate_sequence
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        storage.firstCandidateSequence() ==
        storage.secondCandidateSequence()
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(
        logger.getCompletionStatus(event.getEventId()) ==
        EventCompletionStatus::APPENDED
    );

    // The completed FIFO must not append again.
    RELIABLE_AGENT_RUNTIME_REQUIRE(
        logger.processNext(retry_time).status ==
        EventAppendAttemptStatus::NO_PENDING_EVENT
    );

    RELIABLE_AGENT_RUNTIME_REQUIRE(storage.appendCalls() == 2);
}
