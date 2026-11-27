#ifndef EVENT_LOGGER_HPP
#define EVENT_LOGGER_HPP

#include "runtime/event_logger/cooldown_controller.hpp"
#include "runtime/event_logger/event_logger_entry.hpp"
#include "runtime/event_logger/event_completion_source.hpp"
#include "runtime/event_logger/event_id_provider.hpp"
#include "runtime/event_logger/event_storage.hpp"
#include "runtime/event_logger/event_submission_service.hpp"

#include <deque>
#include <string>
#include <unordered_map>
#include <cstdint>
namespace runtime
{

class EventLogger final
    : public IEventSubmissionService,
      public IEventCompletionSource
{
private:
    IEventStorage& storage_;
    ICooldownController& cooldown_controller_;
    IEventIdProvider& event_id_provider_;

    std::unordered_map<std::string, EventLoggerEntry>
        entries_;

    std::deque<std::string> pending_fifo_;

    [[nodiscard]]
    bool isValidEventData(const EventData& data) const noexcept;

    std::uint64_t next_append_sequence_{1};

    bool sequence_exhausted_{false};

    void synchronizeSequenceAfterCommit(std::uint64_t stored_sequence) noexcept;

public:
    EventLogger(IEventStorage& storage, ICooldownController& cooldown_controller, IEventIdProvider& event_id_provider) noexcept;

    EventLogger(const EventLogger&) = delete;
    EventLogger& operator=(const EventLogger&) = delete;

    EventLogger(EventLogger&&) = delete;
    EventLogger& operator=(EventLogger&&) = delete;

    [[nodiscard]]
    PendingEvent createEvent(EventData data) override;

    [[nodiscard]]
    EventSubmissionResult submit(const PendingEvent& event) override;

    [[nodiscard]]
    EventCompletionStatus getCompletionStatus(const EventId& event_id) const override;

    [[nodiscard]]
    EventAppendAttemptResult processNext(MonotonicTimePoint now);

    [[nodiscard]]
    EventReconciliationResult reconcileHead();
};

} // namespace runtime

#endif // EVENT_LOGGER_HPP
