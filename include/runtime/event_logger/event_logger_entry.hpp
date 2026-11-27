#ifndef EVENT_LOGGER_ENTRY_HPP
#define EVENT_LOGGER_ENTRY_HPP

#include "runtime/event_logger/event_record.hpp"
#include "runtime/event_logger/event_statuses.hpp"

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace runtime
{

enum class EventLoggerEntryState
{
    QUEUED,
    APPENDING,
    OUTCOME_UNKNOWN,
    APPENDED,
    CONFLICT_BLOCKED
};

class EventLoggerEntry final
{
private:
    const PendingEvent event_;

    EventLoggerEntryState state_{EventLoggerEntryState::QUEUED};

    std::optional<EventAppendAttemptStatus> last_attempt_status_;

    std::optional<EventRecord> candidate_record_;

public:
    explicit EventLoggerEntry(PendingEvent event) : event_(std::move(event))
    {
    }

    EventLoggerEntry(const EventLoggerEntry&) = delete;
    EventLoggerEntry& operator=(const EventLoggerEntry&) = delete;

    EventLoggerEntry(EventLoggerEntry&&) = default;
    EventLoggerEntry& operator=(EventLoggerEntry&&) = delete;

    [[nodiscard]]
    const PendingEvent& getEvent() const noexcept
    {
        return event_;
    }

    [[nodiscard]]
    EventLoggerEntryState getState() const noexcept
    {
        return state_;
    }

    void setState(EventLoggerEntryState state) noexcept
    {
        state_ = state;
    }

    [[nodiscard]]
    const std::optional<EventAppendAttemptStatus>& getLastAttemptStatus() const noexcept
    {
        return last_attempt_status_;
    }

    void setLastAttemptStatus(EventAppendAttemptStatus status)
    {
        last_attempt_status_ = status;
    }

    [[nodiscard]]
    bool hasCandidateRecord() const noexcept
    {
        return candidate_record_.has_value();
    }

    [[nodiscard]]
    const EventRecord* getCandidateRecord() const noexcept
    {
        if (!candidate_record_)
        {
            return nullptr;
        }

        return &candidate_record_.value();
    }

    const EventRecord& ensureCandidateRecord(std::uint64_t append_sequence)
    {
        if (append_sequence == 0)
        {
            throw std::invalid_argument("Candidate append sequence must be greater than zero");
        }

        if (candidate_record_)
        {
            if (candidate_record_->getAppendSequence() != append_sequence)
            {
                throw std::logic_error("Candidate append sequence cannot be changed");
            }

            return candidate_record_.value();
        }

        candidate_record_.emplace(event_, append_sequence);

        return candidate_record_.value();
    }

    void clearCandidateRecord() noexcept
    {
        candidate_record_.reset();
    }
};

static_assert(
    !std::is_copy_constructible_v<EventLoggerEntry>, "EventLoggerEntry must not be copy-constructible");

static_assert(
    std::is_move_constructible_v<EventLoggerEntry>, "EventLoggerEntry must be move-constructible");

static_assert(!std::is_copy_assignable_v<EventLoggerEntry>, "EventLoggerEntry must not be copy-assignable");

static_assert(!std::is_move_assignable_v<EventLoggerEntry>,"EventLoggerEntry must not be move-assignable");

} // namespace runtime

#endif // EVENT_LOGGER_ENTRY_HPP
