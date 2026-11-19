#include "runtime/restriction_registry/restriction_registry.hpp"

#include <stdexcept>
#include <utility>
#include <limits>

namespace runtime
{

namespace
{

bool containsNonWhitespace(const std::string& value) noexcept
{
    for (char character : value)
    {
        if (character != ' '  && character != '\t' && character != '\n' && character != '\r' && character != '\f' && character != '\v')
        {
            return true;
        }
    }

    return false;
}

bool isValidRestrictionType(RestrictionType type) noexcept
{
    switch (type)
    {
        case RestrictionType::UNRESOLVED_OPERATION:
        case RestrictionType::EXECUTOR_HEALTH:
        case RestrictionType::COOLDOWN:
        case RestrictionType::OTHER_POLICY:
            return true;
    }

    return false;
}

bool hasValidExpirationMetadata(RestrictionType type, const std::optional<TimePoint>& expires_at) noexcept
{
    switch (type)
    {
        case RestrictionType::UNRESOLVED_OPERATION:
        case RestrictionType::EXECUTOR_HEALTH:
            return !expires_at.has_value();

        case RestrictionType::COOLDOWN:
            return expires_at.has_value();

        case RestrictionType::OTHER_POLICY:
            return true;
    }

    return false;
}

const char* blockingReasonFor(RestrictionType type) noexcept
{
    switch (type)
    {
        case RestrictionType::UNRESOLVED_OPERATION:
            return "Unresolved operation";

        case RestrictionType::EXECUTOR_HEALTH:
            return "Executor health restriction";

        case RestrictionType::COOLDOWN:
            return "Cooldown restriction";

        case RestrictionType::OTHER_POLICY:
            return "Other policy restriction";
    }

    return "Unknown restriction";
}

} // namespace

RestrictionRegistry::RestrictionRegistry(IClock& clock, IEventAppender& event_appender) : clock_(clock), event_appender_(event_appender)
{
}

std::optional<RestrictionSnapshot> RestrictionRegistry::getRestriction(const RestrictionId& restriction_id) const
{
    for (const RestrictionRecord& record : records_)
    {
        if (record.restriction_id == restriction_id)
        {
            return record.createSnapshot();
        }
    }

    return std::nullopt;
}

std::vector<RestrictionSnapshot> RestrictionRegistry::queryRestrictions(const RestrictionQuery& criteria) const
{
    std::vector<RestrictionSnapshot> results;

    for (const RestrictionRecord& record : records_)
    {
        if (criteria.restriction_type.has_value() && record.restriction_type != criteria.restriction_type.value())
        {
            continue;
        }

        if (criteria.status.has_value() && record.status != criteria.status.value())
        {
            continue;
        }

        results.push_back(record.createSnapshot());
    }

    return results;
}

RestrictionRegistrationResult RestrictionRegistry::registerRestriction(RestrictionActivationAuthorization& authorization)
{
    // 1. Consume authorization.
    if (!authorization.tryConsume())
    {
        return RestrictionRegistrationResult::AUTHORIZATION_ALREADY_USED;
    }

    // 2. Validate authorization identity and basic consistency.
    const RestrictionId& restriction_id = authorization.getRestrictionId();
    const RestrictionType restriction_type = authorization.getRestrictionType();
    const std::optional<TimePoint>& expires_at = authorization.getExpiresAt();
    const std::string& activation_reason = authorization.getActivationReason();

    if (restriction_id.getValue().empty() || !isValidRestrictionType(restriction_type) || !containsNonWhitespace(activation_reason))
    {
        return RestrictionRegistrationResult::AUTHORIZATION_MISMATCH;
    }

    // 3. Reject duplicate identifiers.
    for (const RestrictionRecord& record : records_)
    {
        if (record.restriction_id == restriction_id)
        {
            return RestrictionRegistrationResult::RESTRICTION_ALREADY_EXISTS;
        }
    }

    // 4. Validate restriction type and expiry policy.
    if (!hasValidExpirationMetadata(restriction_type, expires_at))
    {
        return RestrictionRegistrationResult::INVALID_RESTRICTION_METADATA;
    }

    // 5. Capture creation time from the injected clock.
    const TimePoint created_at = clock_.now();

    // 6. Expiry must be strictly later than creation time.
    if (expires_at.has_value() && expires_at.value() <= created_at)
    {
        return RestrictionRegistrationResult::EXPIRATION_NOT_IN_FUTURE;
    }

    // 7. Construct the candidate record and event.
    RestrictionRecord candidate(restriction_id, restriction_type, created_at, expires_at, activation_reason);

    const EventId event_id = event_appender_.generateEventId();

    RestrictionRegisteredEvent registered_event
    {
        restriction_id,
        restriction_type,
        RestrictionStatus::ACTIVE,
        1,
        expires_at,
        activation_reason
    };

    RestrictionRegistryEvent event
    {
        event_id,
        created_at,
        RestrictionRegistryEventPayload{std::move(registered_event)}
    };

    // 8. Prepare storage before attempting event append.
    if (records_.size() == records_.max_size())
    {
        throw std::length_error("RestrictionRegistry capacity exhausted");
    }

    records_.reserve(records_.size() + 1);

    // 9. Append the event before committing the record.
    const EventAppendResult append_result = event_appender_.append(event);

    switch (append_result)
    {
        case EventAppendResult::REJECTED_BY_POLICY:
            return RestrictionRegistrationResult::EVENT_APPEND_REJECTED;

        case EventAppendResult::INVALID_EVENT:
            return RestrictionRegistrationResult::EVENT_INVALID;

        case EventAppendResult::APPENDED:
            break;

        default:
            return RestrictionRegistrationResult::EVENT_INVALID;
    }

    // 10. Commit the record after successful event append.
    records_.push_back(std::move(candidate));

    return RestrictionRegistrationResult::REGISTERED;
}


RestrictionReleaseResult RestrictionRegistry::releaseRestriction(RestrictionReleaseAuthorization& authorization)
{
    // 1. Consume authorization.
    if (!authorization.tryConsume())
    {
        return RestrictionReleaseResult::AUTHORIZATION_ALREADY_USED;
    }

    // 2. Validate basic authorization consistency.
    const RestrictionId& restriction_id = authorization.getRestrictionId();
    const RestrictionType restriction_type = authorization.getRestrictionType();
    const std::uint64_t expected_version = authorization.getExpectedVersion();
    const std::string& release_reason = authorization.getReleaseReason();

    if (restriction_id.getValue().empty() || !isValidRestrictionType(restriction_type) || expected_version == 0)
    {
        return RestrictionReleaseResult::AUTHORIZATION_MISMATCH;
    }

    // 3. Locate the restriction.
    auto record_iterator = records_.begin();

    for (; record_iterator != records_.end(); ++record_iterator)
    {
        if (record_iterator->restriction_id == restriction_id)
        {
            break;
        }
    }

    if (record_iterator == records_.end())
    {
        return RestrictionReleaseResult::RESTRICTION_NOT_FOUND;
    }

    RestrictionRecord& record = *record_iterator;

    // 4. Validate authorization binding and record integrity.
    if (record.restriction_id != restriction_id || record.restriction_type != restriction_type)
    {
        return RestrictionReleaseResult::AUTHORIZATION_MISMATCH;
    }

    if (!record.isConsistent())
    {
        return RestrictionReleaseResult::RECORD_INCONSISTENT;
    }

    // 5. Reject records that are already terminal.
    if (record.status == RestrictionStatus::RELEASED)
    {
        return RestrictionReleaseResult::RESTRICTION_ALREADY_RELEASED;
    }

    if (record.status == RestrictionStatus::EXPIRED)
    {
        return RestrictionReleaseResult::RESTRICTION_ALREADY_EXPIRED;
    }

    // 6. Check authorization freshness.
    if (record.version != expected_version)
    {
        return RestrictionReleaseResult::STALE_RECORD;
    }

    // 7. Validate release justification.
    if (!containsNonWhitespace(release_reason))
    {
        return RestrictionReleaseResult::MISSING_JUSTIFICATION;
    }

    // 8. Validate transition.
    if (!record.canTransitionTo(RestrictionStatus::RELEASED))
    {
        return RestrictionReleaseResult::INVALID_TRANSITION;
    }

    // 9. Ensure the version can be incremented safely.
    if (record.version == std::numeric_limits<std::uint64_t>::max())
    {
        return RestrictionReleaseResult::VERSION_EXHAUSTED;
    }

    // 10. Prepare the release event.
    const std::uint64_t previous_version = record.version;
    const std::uint64_t new_version = previous_version + 1;

    const TimePoint event_timestamp = clock_.now();
    const EventId event_id = event_appender_.generateEventId();

    RestrictionReleasedEvent released_event
    {
        record.restriction_id,
        record.restriction_type,
        record.status,
        RestrictionStatus::RELEASED,
        previous_version,
        new_version,
        release_reason
    };

    RestrictionRegistryEvent event
    {
        event_id,
        event_timestamp,
        RestrictionRegistryEventPayload{std::move(released_event)}
    };

    // 11. Append the event before changing the record.
    const EventAppendResult append_result = event_appender_.append(event);

    switch (append_result)
    {
        case EventAppendResult::REJECTED_BY_POLICY:
            return RestrictionReleaseResult::EVENT_APPEND_REJECTED;

        case EventAppendResult::INVALID_EVENT:
            return RestrictionReleaseResult::EVENT_INVALID;

        case EventAppendResult::APPENDED:
            break;

        default:
            return RestrictionReleaseResult::EVENT_INVALID;
    }

    // 12. Commit the transition.
    record.commitTransition(RestrictionStatus::RELEASED);

    return RestrictionReleaseResult::RELEASED;
}


RestrictionAssessmentResult RestrictionRegistry::assessRestrictions()
{
    // Capture time exactly once for this assessment.
    const TimePoint assessment_time = clock_.now();

    std::vector<RestrictionExpirationFailure> expiration_failures;

    // Reserve enough capacity before processing any expirations.
    expiration_failures.reserve(records_.size());

    // Phase 1: Process due expirations independently.
    for (RestrictionRecord& record : records_)
    {
        if (record.status != RestrictionStatus::ACTIVE || !record.expires_at.has_value() || record.expires_at.value() > assessment_time)
        {
            continue;
        }

        // Validate record integrity.
        if (!record.isConsistent())
        {
            throw std::logic_error("Inconsistent restriction record encountered during assessment");
        }

        if (!record.canTransitionTo(RestrictionStatus::EXPIRED))
        {
            throw std::logic_error("Invalid expiration transition encountered during assessment");
        }

        // Version exhaustion leaves the record unchanged.
        if (record.version == std::numeric_limits<std::uint64_t>::max())
        {
            continue;
        }

        const std::uint64_t previous_version = record.version;
        const std::uint64_t new_version = previous_version + 1;

        // Prepare the expiration event.
        const EventId event_id = event_appender_.generateEventId();

        RestrictionExpiredEvent expired_event
        {
            record.restriction_id,
            record.restriction_type,
            RestrictionStatus::ACTIVE,
            RestrictionStatus::EXPIRED,
            previous_version,
            new_version,
            record.expires_at.value()
        };

        RestrictionRegistryEvent event
        {
            event_id,
            assessment_time,
            RestrictionRegistryEventPayload{std::move(expired_event)}
        };

        // Append before changing the record.
        const EventAppendResult append_result = event_appender_.append(event);

        switch (append_result)
        {
            case EventAppendResult::APPENDED:
                record.commitTransition(RestrictionStatus::EXPIRED);
                break;

            case EventAppendResult::REJECTED_BY_POLICY:
            case EventAppendResult::INVALID_EVENT:
                expiration_failures.push_back(
                    RestrictionExpirationFailure
                    {
                        record.restriction_id,
                        event_id,
                        append_result
                    });
                break;

            default:
                expiration_failures.push_back(
                    RestrictionExpirationFailure
                    {
                        record.restriction_id,
                        event_id,
                        EventAppendResult::INVALID_EVENT
                    });
                break;
        }
    }

    // Phase 2: Build the assessment from records still ACTIVE.
    RestrictionAssessment assessment
    {
        true,
        {},
        std::nullopt
    };

    assessment.active_restrictions.reserve(records_.size());

    for (const RestrictionRecord& record : records_)
    {
        if (record.status != RestrictionStatus::ACTIVE)
        {
            continue;
        }

        assessment.active_restrictions.push_back(
            RestrictionInfo
            {
                record.restriction_id,
                record.restriction_type,
                true,
                blockingReasonFor(record.restriction_type)
            });

        // Find the earliest known future reassessment boundary.
        if (record.expires_at.has_value() &&
            record.expires_at.value() > assessment_time)
        {
            if (!assessment.next_reassessment_at.has_value() || record.expires_at.value() <assessment.next_reassessment_at.value())
            {
                assessment.next_reassessment_at = record.expires_at.value();
            }
        }
    }

    assessment.eligible = assessment.active_restrictions.empty();

    return RestrictionAssessmentResult
    {
        std::move(assessment),
        std::move(expiration_failures)
    };
}

} // namespace runtime
