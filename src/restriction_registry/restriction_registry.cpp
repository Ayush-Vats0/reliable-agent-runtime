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
        case RestrictionType::RUNTIME_COORDINATION:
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
        case RestrictionType::RUNTIME_COORDINATION:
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

        case RestrictionType::RUNTIME_COORDINATION:
            return "Runtime coordination restriction";
    }

    return "Unknown restriction";
}

} // namespace

RestrictionRegistry::RestrictionRegistry(IClock& clock, IEventSubmissionService& event_submission_service, IEventCompletionSource& event_completion_source)
    : clock_(clock), event_submission_service_(event_submission_service), event_completion_source_(event_completion_source)
{
}

bool RestrictionRegistry::hasTransactionForRestriction(const RestrictionId& restriction_id) const noexcept
{
    for (const auto& entry : pending_event_transactions_)
    {
        if (entry.second.restriction_id == restriction_id)
        {
            return true;
        }
    }

    return false;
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

    // 2. Read and validate authorization data.
    const RestrictionId& restriction_id = authorization.getRestrictionId();
    const RestrictionType restriction_type = authorization.getRestrictionType();
    const std::optional<TimePoint>& expires_at = authorization.getExpiresAt();
    const std::string& activation_reason = authorization.getActivationReason();

    if (restriction_id.getValue().empty() || !isValidRestrictionType(restriction_type) || !containsNonWhitespace(activation_reason))
    {
        return RestrictionRegistrationResult::AUTHORIZATION_MISMATCH;
    }

    // 3. Reject an existing restriction.
    for (const RestrictionRecord& record : records_)
    {
        if (record.restriction_id == restriction_id)
        {
            return RestrictionRegistrationResult::RESTRICTION_ALREADY_EXISTS;
        }
    }

    // 4. Reject an identifier involved in another retained transaction.
    if (hasTransactionForRestriction(restriction_id))
    {
        return RestrictionRegistrationResult::RESTRICTION_ALREADY_EXISTS;
    }

    // 5. Validate restriction type and expiry policy.
    if (!hasValidExpirationMetadata(restriction_type, expires_at))
    {
        return RestrictionRegistrationResult::INVALID_RESTRICTION_METADATA;
    }

    // 6. Capture creation time.
    const TimePoint created_at = clock_.now();

    if (expires_at.has_value() && expires_at.value() <= created_at)
    {
        return RestrictionRegistrationResult::EXPIRATION_NOT_IN_FUTURE;
    }

    // 7. Prepare the candidate record.
    RestrictionRecord candidate(restriction_id, restriction_type, created_at, expires_at, activation_reason);

    // 8. Reserve Registry record capacity before submitting an event.
    if (records_.size() == records_.max_size())
    {
        throw std::length_error("RestrictionRegistry capacity exhausted");
    }

    records_.reserve(records_.size() + 1);

    // 9. Construct the domain event payload.
    RestrictionRegisteredEvent registered_event
    {
        restriction_id,
        restriction_type,
        RestrictionStatus::ACTIVE,
        1,
        expires_at,
        activation_reason
    };

    EventData event_data
    {
        EventDomain::RESTRICTION,
        EventSource::RESTRICTION_REGISTRY,
        EventPayload{std::move(registered_event)}
    };

    // 10. Let Event Logger create the immutable PendingEvent.
    PendingEvent pending_event = event_submission_service_.createEvent(std::move(event_data));

    const std::string event_id = pending_event.getEventId().getValue();

    // 11. Insert the transaction before submitting it.
    auto insertion_result = pending_event_transactions_.try_emplace(
        event_id,
        std::move(pending_event),
        restriction_id,
        RestrictionEventTransactionKind::REGISTRATION,
        std::optional<RestrictionRecord>{std::move(candidate)},
        std::nullopt,
        std::nullopt,
        RestrictionStatus::ACTIVE,
        std::nullopt
    );

    if (!insertion_result.second)
    {
        // A generated Event ID already belongs to another retained transaction.
        return RestrictionRegistrationResult::EVENT_ID_CONFLICT;
    }

    auto transaction_iterator = insertion_result.first;

    // 12. Submit the canonical PendingEvent retained by the Registry.
    EventSubmissionResult submission_result{EventSubmissionStatus::SUBMISSION_FAILED};

    bool submission_threw = false;

    try
    {
        submission_result = event_submission_service_.submit(transaction_iterator->second.event);
    }
    catch (...)
    {
        /*
         * The submission outcome is uncertain.
         * Do not discard the transaction or recreate the event.
         */
        submission_threw = true;
    }

    // 13. A definitive submission rejection is safe to remove.
    if (!submission_threw)
    {
        switch (submission_result.status)
        {
            case EventSubmissionStatus::INVALID_EVENT:
                pending_event_transactions_.erase(transaction_iterator);
                return RestrictionRegistrationResult::EVENT_INVALID;

            case EventSubmissionStatus::EVENT_ID_CONFLICT:
                pending_event_transactions_.erase(transaction_iterator);
                return RestrictionRegistrationResult::EVENT_ID_CONFLICT;

            case EventSubmissionStatus::SUBMISSION_FAILED:
                pending_event_transactions_.erase(transaction_iterator);
                return RestrictionRegistrationResult::EVENT_SUBMISSION_FAILED;

            case EventSubmissionStatus::QUEUED:
            case EventSubmissionStatus::ALREADY_QUEUED:
                transaction_iterator->second.latest_issue = RestrictionEventTransactionIssue::PENDING;

                return RestrictionRegistrationResult::PENDING;

            case EventSubmissionStatus::ALREADY_APPENDED:
                // Completion is checked below before committing Registry state.
                break;
        }
    }

    // 14. Inspect the completion status.
    EventCompletionStatus completion_status = EventCompletionStatus::OUTCOME_UNKNOWN;

    try
    {
        completion_status = event_completion_source_.getCompletionStatus(transaction_iterator->second.event.getEventId());
    }
    catch (...)
    {
        /*
         * A completion lookup exception cannot establish whether
         * the event was appended.
         */
        transaction_iterator->second.latest_issue = RestrictionEventTransactionIssue::OUTCOME_UNKNOWN;

        return RestrictionRegistrationResult::PENDING;
    }

    // 15. Commit only after authoritative append confirmation.
    if (completion_status == EventCompletionStatus::APPENDED)
    {
        if (!transaction_iterator->second.candidate_record.has_value() || transaction_iterator->second.expected_prior_status.has_value()
           || transaction_iterator->second.expected_prior_version.has_value() || transaction_iterator->second.target_status != RestrictionStatus::ACTIVE)
        {
           transaction_iterator->second.latest_issue = RestrictionEventTransactionIssue::STATE_CONFLICT;

           return RestrictionRegistrationResult::PENDING;
    }

    const RestrictionRecord& candidate = transaction_iterator->second.candidate_record.value();

    if (!candidate.isConsistent() || candidate.restriction_id != restriction_id || candidate.status != RestrictionStatus::ACTIVE
       || candidate.version != 1)
    {
       transaction_iterator->second.latest_issue = RestrictionEventTransactionIssue::STATE_CONFLICT;

       return RestrictionRegistrationResult::PENDING;
    }

        records_.push_back(std::move(*transaction_iterator->second.candidate_record));

        pending_event_transactions_.erase(transaction_iterator);

        return RestrictionRegistrationResult::REGISTERED;
    }

    // 16. Retain every non-appended completion state.
    switch (completion_status)
    {
        case EventCompletionStatus::PENDING:
            transaction_iterator->second.latest_issue = RestrictionEventTransactionIssue::PENDING;
            break;

        case EventCompletionStatus::OUTCOME_UNKNOWN:
            transaction_iterator->second.latest_issue = RestrictionEventTransactionIssue::OUTCOME_UNKNOWN;
            break;

        case EventCompletionStatus::NOT_FOUND:
            transaction_iterator->second.latest_issue = RestrictionEventTransactionIssue::EVENT_NOT_FOUND;
            break;

        case EventCompletionStatus::TERMINAL_FAILURE:
            transaction_iterator->second.latest_issue = RestrictionEventTransactionIssue::TERMINAL_FAILURE;
            break;

        case EventCompletionStatus::APPENDED:
            // Handled above.
            break;
    }

    return RestrictionRegistrationResult::PENDING;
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

    // 5. Do not create another transaction for this restriction.
    if (hasTransactionForRestriction(restriction_id))
    {
        return RestrictionReleaseResult::PENDING;
    }

    // 6. Reject records that are already terminal.
    if (record.status == RestrictionStatus::RELEASED)
    {
        return RestrictionReleaseResult::RESTRICTION_ALREADY_RELEASED;
    }

    if (record.status == RestrictionStatus::EXPIRED)
    {
        return RestrictionReleaseResult::RESTRICTION_ALREADY_EXPIRED;
    }

    // 7. Check authorization freshness.
    if (record.version != expected_version)
    {
        return RestrictionReleaseResult::STALE_RECORD;
    }

    // 8. Validate release justification.
    if (!containsNonWhitespace(release_reason))
    {
        return RestrictionReleaseResult::MISSING_JUSTIFICATION;
    }

    // 9. Validate transition.
    if (!record.canTransitionTo(RestrictionStatus::RELEASED))
    {
        return RestrictionReleaseResult::INVALID_TRANSITION;
    }

    // 10. Ensure the version can be incremented safely.
    if (record.version == std::numeric_limits<std::uint64_t>::max())
    {
        return RestrictionReleaseResult::VERSION_EXHAUSTED;
    }

    const std::uint64_t previous_version = record.version;
    const std::uint64_t new_version = previous_version + 1;

    // 11. Construct the release event payload.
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

    EventData event_data
    {
        EventDomain::RESTRICTION,
        EventSource::RESTRICTION_REGISTRY,
        EventPayload{std::move(released_event)}
    };

    // 12. Let Event Logger create the immutable PendingEvent.
    PendingEvent pending_event = event_submission_service_.createEvent(std::move(event_data));

    const std::string event_id = pending_event.getEventId().getValue();

    // 13. Insert the transaction before submitting it.
    auto insertion_result = pending_event_transactions_.try_emplace(event_id, std::move(pending_event), restriction_id, RestrictionEventTransactionKind::RELEASE,
        std::nullopt, RestrictionStatus::ACTIVE, previous_version, RestrictionStatus::RELEASED, std::nullopt);

    if (!insertion_result.second)
    {
        return RestrictionReleaseResult::EVENT_ID_CONFLICT;
    }

    auto transaction_iterator = insertion_result.first;

    // 14. Submit the canonical event retained by the Registry.
    EventSubmissionResult submission_result
    {
        EventSubmissionStatus::SUBMISSION_FAILED
    };

    bool submission_threw = false;

    try
    {
        submission_result = event_submission_service_.submit(transaction_iterator->second.event);
    }
    catch (...)
    {
        submission_threw = true;
    }

    // 15. Handle definitive submission rejection.
    if (!submission_threw)
    {
        switch (submission_result.status)
        {
            case EventSubmissionStatus::INVALID_EVENT:
                pending_event_transactions_.erase(transaction_iterator);
                return RestrictionReleaseResult::EVENT_INVALID;

            case EventSubmissionStatus::EVENT_ID_CONFLICT:
                pending_event_transactions_.erase(transaction_iterator);
                return RestrictionReleaseResult::EVENT_ID_CONFLICT;

            case EventSubmissionStatus::SUBMISSION_FAILED:
                pending_event_transactions_.erase(transaction_iterator);
                return RestrictionReleaseResult::EVENT_SUBMISSION_FAILED;

            case EventSubmissionStatus::QUEUED:
            case EventSubmissionStatus::ALREADY_QUEUED:
                transaction_iterator->second.latest_issue = RestrictionEventTransactionIssue::PENDING;

                return RestrictionReleaseResult::PENDING;

            case EventSubmissionStatus::ALREADY_APPENDED:
                break;
        }
    }

    // 16. Inspect completion status.
    EventCompletionStatus completion_status = EventCompletionStatus::OUTCOME_UNKNOWN;

    try
    {
        completion_status = event_completion_source_.getCompletionStatus(transaction_iterator->second.event.getEventId());
    }
    catch (...)
    {
        transaction_iterator->second.latest_issue = RestrictionEventTransactionIssue::OUTCOME_UNKNOWN;

        return RestrictionReleaseResult::PENDING;
    }

    // 17. Commit only after confirmed append and state validation.
    if (completion_status == EventCompletionStatus::APPENDED)
    {
        const auto& transaction = transaction_iterator->second;

        if (!record.isConsistent() || record.status != transaction.expected_prior_status.value() || record.version != transaction.expected_prior_version.value()
            || !record.canTransitionTo(transaction.target_status))
        {
            transaction_iterator->second.latest_issue = RestrictionEventTransactionIssue::STATE_CONFLICT;

            return RestrictionReleaseResult::PENDING;
        }

        record.commitTransition(RestrictionStatus::RELEASED);

        pending_event_transactions_.erase(transaction_iterator);

        return RestrictionReleaseResult::RELEASED;
    }

    // 18. Retain every non-appended completion state.
    switch (completion_status)
    {
        case EventCompletionStatus::PENDING:
            transaction_iterator->second.latest_issue = RestrictionEventTransactionIssue::PENDING;
            break;

        case EventCompletionStatus::OUTCOME_UNKNOWN:
            transaction_iterator->second.latest_issue = RestrictionEventTransactionIssue::OUTCOME_UNKNOWN;
            break;

        case EventCompletionStatus::NOT_FOUND:
            transaction_iterator->second.latest_issue = RestrictionEventTransactionIssue::EVENT_NOT_FOUND;
            break;

        case EventCompletionStatus::TERMINAL_FAILURE:
            transaction_iterator->second.latest_issue = RestrictionEventTransactionIssue::TERMINAL_FAILURE;
            break;

        case EventCompletionStatus::APPENDED:
            break;
    }

    return RestrictionReleaseResult::PENDING;
}

RestrictionAssessmentResult RestrictionRegistry::assessRestrictions()
{
    // Capture time exactly once for this assessment.
    const TimePoint assessment_time = clock_.now();

    RestrictionAssessmentResult result{};

    // Reserve result capacity before performing Logger interactions.
    result.pending_expirations.reserve(records_.size());
    result.expiration_issues.reserve(records_.size());
    result.pending_expirations.reserve(records_.size());
    result.expiration_issues.reserve(records_.size());
    result.pending_registrations.reserve(pending_event_transactions_.size());

    // Phase 1: Process due expirations.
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

        // Check whether this restriction already has a retained transaction.
        auto existing_transaction = pending_event_transactions_.end();

        for (auto transaction_iterator = pending_event_transactions_.begin();
             transaction_iterator != pending_event_transactions_.end();
             ++transaction_iterator)
        {
            if (transaction_iterator->second.restriction_id == record.restriction_id)
            {
                existing_transaction = transaction_iterator;
                break;
            }
        }

        if (existing_transaction != pending_event_transactions_.end())
        {
            const auto& transaction = existing_transaction->second;

            // A release transaction already owns the state transition.
            if (transaction.kind != RestrictionEventTransactionKind::EXPIRATION)
            {
                continue;
            }

            const RestrictionEventTransactionIssue issue = transaction.latest_issue.value_or(RestrictionEventTransactionIssue::PENDING);

            if (issue == RestrictionEventTransactionIssue::PENDING)
            {
                result.pending_expirations.push_back(
                    RestrictionExpirationPending
                    {
                        record.restriction_id,
                        transaction.event.getEventId()
                    }
                );
            }
            else
            {
                result.expiration_issues.push_back(
                    RestrictionExpirationIssue
                    {
                        record.restriction_id,
                        transaction.event.getEventId(),
                        issue
                    }
                );
            }

            continue;
        }

        const std::uint64_t previous_version = record.version;
        const std::uint64_t new_version = previous_version + 1;

        // Construct the expiration event payload.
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

        EventData event_data
        {
            EventDomain::RESTRICTION,
            EventSource::RESTRICTION_REGISTRY,
            EventPayload{std::move(expired_event)}
        };

        // Let Event Logger create the immutable PendingEvent.
        PendingEvent pending_event = event_submission_service_.createEvent(std::move(event_data));

        const std::string event_id = pending_event.getEventId().getValue();

        // Retain the transaction before submitting.
        auto insertion_result = pending_event_transactions_.try_emplace(
            event_id,
            std::move(pending_event),
            record.restriction_id,
            RestrictionEventTransactionKind::EXPIRATION,
            std::nullopt,
            RestrictionStatus::ACTIVE,
            previous_version,
            RestrictionStatus::EXPIRED,
            std::nullopt
        );

        if (!insertion_result.second)
        {
            result.expiration_issues.push_back(
                RestrictionExpirationIssue
                {
                    record.restriction_id,
                    insertion_result.first->second.event.getEventId(),
                    RestrictionEventTransactionIssue::EVENT_ID_CONFLICT
                }
            );

            continue;
        }

        auto transaction_iterator = insertion_result.first;

        // Submit the canonical event retained by the Registry.
        EventSubmissionResult submission_result
        {
            EventSubmissionStatus::SUBMISSION_FAILED
        };

        bool submission_threw = false;

        try
        {
            submission_result = event_submission_service_.submit(transaction_iterator->second.event);
        }
        catch (...)
        {
            submission_threw = true;
        }

        // Handle definitive submission rejection.
        if (!submission_threw)
        {
            std::optional<RestrictionEventTransactionIssue> submission_issue;

            switch (submission_result.status)
            {
                case EventSubmissionStatus::INVALID_EVENT:
                    submission_issue = RestrictionEventTransactionIssue::INVALID_EVENT;
                    break;

                case EventSubmissionStatus::EVENT_ID_CONFLICT:
                    submission_issue = RestrictionEventTransactionIssue::EVENT_ID_CONFLICT;
                    break;

                case EventSubmissionStatus::SUBMISSION_FAILED:
                    submission_issue = RestrictionEventTransactionIssue::SUBMISSION_FAILED;
                    break;

                case EventSubmissionStatus::QUEUED:
                case EventSubmissionStatus::ALREADY_QUEUED:
                    transaction_iterator->second.latest_issue = RestrictionEventTransactionIssue::PENDING;

                    result.pending_expirations.push_back(
                        RestrictionExpirationPending
                        {
                            record.restriction_id,
                            transaction_iterator->second.event.getEventId()
                        }
                    );

                    continue;

                case EventSubmissionStatus::ALREADY_APPENDED:
                    break;
            }

            if (submission_issue.has_value())
            {
                const EventId failed_event_id = transaction_iterator->second.event.getEventId();

                pending_event_transactions_.erase(transaction_iterator);

                result.expiration_issues.push_back(
                    RestrictionExpirationIssue
                    {
                        record.restriction_id,
                        failed_event_id,
                        submission_issue.value()
                    }
                );

                continue;
            }
        }

        // Inspect completion after ALREADY_APPENDED or an uncertain submission.
        EventCompletionStatus completion_status = EventCompletionStatus::OUTCOME_UNKNOWN;

        try
        {
            completion_status = event_completion_source_.getCompletionStatus(transaction_iterator->second.event.getEventId());
        }
        catch (...)
        {
            transaction_iterator->second.latest_issue = RestrictionEventTransactionIssue::OUTCOME_UNKNOWN;

            result.expiration_issues.push_back(
                RestrictionExpirationIssue
                {
                    record.restriction_id,
                    transaction_iterator->second.event.getEventId(),
                    RestrictionEventTransactionIssue::OUTCOME_UNKNOWN
                }
            );

            continue;
        }

        // Commit only after confirmed append and state validation.
        if (completion_status == EventCompletionStatus::APPENDED)
        {
            const auto& transaction = transaction_iterator->second;

            if (!record.isConsistent() || record.status != transaction.expected_prior_status.value() || record.version != transaction.expected_prior_version.value()
                || !record.canTransitionTo(transaction.target_status))
            {
                transaction_iterator->second.latest_issue = RestrictionEventTransactionIssue::STATE_CONFLICT;

                result.expiration_issues.push_back(
                    RestrictionExpirationIssue
                    {
                        record.restriction_id,
                        transaction_iterator->second.event.getEventId(),
                        RestrictionEventTransactionIssue::STATE_CONFLICT
                    }
                );

                continue;
            }

            record.commitTransition(RestrictionStatus::EXPIRED);

            pending_event_transactions_.erase(transaction_iterator);

            continue;
        }

        RestrictionEventTransactionIssue completion_issue = RestrictionEventTransactionIssue::OUTCOME_UNKNOWN;

        switch (completion_status)
        {
            case EventCompletionStatus::PENDING:
                completion_issue = RestrictionEventTransactionIssue::PENDING;
                break;

            case EventCompletionStatus::OUTCOME_UNKNOWN:
                completion_issue = RestrictionEventTransactionIssue::OUTCOME_UNKNOWN;
                break;

            case EventCompletionStatus::NOT_FOUND:
                completion_issue = RestrictionEventTransactionIssue::EVENT_NOT_FOUND;
                break;

            case EventCompletionStatus::TERMINAL_FAILURE:
                completion_issue = RestrictionEventTransactionIssue::TERMINAL_FAILURE;
                break;

            case EventCompletionStatus::APPENDED:
                break;
        }

        transaction_iterator->second.latest_issue = completion_issue;

        if (completion_issue == RestrictionEventTransactionIssue::PENDING)
        {
            result.pending_expirations.push_back(
                RestrictionExpirationPending
                {
                    record.restriction_id,
                    transaction_iterator->second.event.getEventId()
                }
            );
        }
        else
        {
            result.expiration_issues.push_back(
                RestrictionExpirationIssue
                {
                    record.restriction_id,
                    transaction_iterator->second.event.getEventId(),
                    completion_issue
                }
            );
        }
    }

    // Report every retained registration transaction.
    // Its candidate record is not yet part of records_ and must not
    // be treated as a committed restriction.
    for (const auto& entry : pending_event_transactions_)
    {
         const auto& transaction = entry.second;

         if (transaction.kind != RestrictionEventTransactionKind::REGISTRATION)
         {
             continue;
         }

         result.pending_registrations.push_back(RestrictionRegistrationPending
         {
            transaction.restriction_id,
            transaction.event.getEventId(),
            transaction.latest_issue.value_or(RestrictionEventTransactionIssue::PENDING)
        });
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
            }
        );

        // Find the earliest known future reassessment boundary.
        if (record.expires_at.has_value() && record.expires_at.value() > assessment_time)
        {
            if (!assessment.next_reassessment_at.has_value() || record.expires_at.value() < assessment.next_reassessment_at.value())
            {
                assessment.next_reassessment_at = record.expires_at.value();
            }
        }
    }

    assessment.eligible = assessment.active_restrictions.empty();

    result.assessment = std::move(assessment);

    return result;
}

RestrictionEventTransactionResolutionResult RestrictionRegistry::resolvePendingEventTransactions()
{
    RestrictionEventTransactionResolutionResult result{};

    const std::size_t transaction_count = pending_event_transactions_.size();

    // Reserve result capacity before querying Event Logger.
    result.committed_event_ids.reserve(transaction_count);
    result.unresolved_transactions.reserve(transaction_count);

    // Count registration transactions that may need a Registry record.
    std::size_t pending_registration_count = 0;

    for (const auto& entry : pending_event_transactions_)
    {
        if (entry.second.kind == RestrictionEventTransactionKind::REGISTRATION)
        {
            ++pending_registration_count;
        }
    }

    // Reserve record capacity before any completion lookup.
    if (pending_registration_count > records_.max_size() - records_.size())
    {
        throw std::length_error("RestrictionRegistry capacity exhausted during transaction resolution");
    }

    records_.reserve(records_.size() + pending_registration_count);

    auto transaction_iterator = pending_event_transactions_.begin();

    while (transaction_iterator != pending_event_transactions_.end())
    {
        PendingRestrictionEventTransaction& transaction = transaction_iterator->second;

        const EventId event_id = transaction.event.getEventId();

        // Terminal issues are retained and reported, but not queried again.
        if (transaction.latest_issue.has_value())
        {
            const RestrictionEventTransactionIssue previous_issue = transaction.latest_issue.value();

            if (previous_issue ==
                    RestrictionEventTransactionIssue::TERMINAL_FAILURE
                || previous_issue ==
                    RestrictionEventTransactionIssue::STATE_CONFLICT
                || previous_issue ==
                    RestrictionEventTransactionIssue::SUBMISSION_FAILED
                || previous_issue ==
                    RestrictionEventTransactionIssue::INVALID_EVENT
                || previous_issue ==
                    RestrictionEventTransactionIssue::EVENT_ID_CONFLICT)
            {
                result.unresolved_transactions.push_back(
                    RestrictionEventTransactionResolution
                    {
                        event_id,
                        transaction.restriction_id,
                        previous_issue
                    }
                );

                ++transaction_iterator;
                continue;
            }
        }

        // Query the completion source. Never process or reconcile the Logger.
        EventCompletionStatus completion_status = EventCompletionStatus::OUTCOME_UNKNOWN;

        try
        {
            completion_status = event_completion_source_.getCompletionStatus(event_id);
        }
        catch (...)
        {
            transaction.latest_issue = RestrictionEventTransactionIssue::OUTCOME_UNKNOWN;

            result.unresolved_transactions.push_back(
                RestrictionEventTransactionResolution
                {
                    event_id,
                    transaction.restriction_id,
                    RestrictionEventTransactionIssue::OUTCOME_UNKNOWN
                }
            );

            ++transaction_iterator;
            continue;
        }

        // Handle confirmed append.
        if (completion_status == EventCompletionStatus::APPENDED)
        {
            bool state_transition_committed = false;

            switch (transaction.kind)
            {
                case RestrictionEventTransactionKind::REGISTRATION:
                {
                    // Registration must have a candidate and no prior record.
                    if (!transaction.candidate_record.has_value()
                        || transaction.expected_prior_status.has_value()
                        || transaction.expected_prior_version.has_value()
                        || transaction.target_status != RestrictionStatus::ACTIVE)
                    {
                        break;
                    }

                    bool restriction_already_exists = false;

                    for (const RestrictionRecord& record : records_)
                    {
                        if (record.restriction_id == transaction.restriction_id)
                        {
                            restriction_already_exists = true;
                            break;
                        }
                    }

                    RestrictionRecord& candidate = transaction.candidate_record.value();

                    if (restriction_already_exists
                        || !candidate.isConsistent()
                        || candidate.restriction_id != transaction.restriction_id
                        || candidate.status != RestrictionStatus::ACTIVE
                        || candidate.version != 1)
                    {
                        break;
                    }

                    records_.push_back(std::move(candidate));

                    state_transition_committed = true;
                    break;
                }

                case RestrictionEventTransactionKind::RELEASE:
                case RestrictionEventTransactionKind::EXPIRATION:
                {
                    // These transaction types must not carry a candidate.
                    if (transaction.candidate_record.has_value()
                        || !transaction.expected_prior_status.has_value()
                        || !transaction.expected_prior_version.has_value()
                        || transaction.expected_prior_status.value() != RestrictionStatus::ACTIVE)
                    {
                        break;
                    }

                    const RestrictionStatus expected_target =
                        transaction.kind == RestrictionEventTransactionKind::RELEASE ? RestrictionStatus::RELEASED : RestrictionStatus::EXPIRED;

                    if (transaction.target_status != expected_target)
                    {
                        break;
                    }

                    RestrictionRecord* matching_record = nullptr;

                    for (RestrictionRecord& record : records_)
                    {
                        if (record.restriction_id == transaction.restriction_id)
                        {
                            matching_record = &record;
                            break;
                        }
                    }

                    if (matching_record == nullptr)
                    {
                        break;
                    }

                    if (!matching_record->isConsistent()
                        || matching_record->status != transaction.expected_prior_status.value()
                        || matching_record->version != transaction.expected_prior_version.value()
                        || !matching_record->canTransitionTo(transaction.target_status))
                    {
                        break;
                    }

                    matching_record->commitTransition(transaction.target_status);

                    state_transition_committed = true;
                    break;
                }
            }

            if (state_transition_committed)
            {
                result.committed_event_ids.push_back(event_id);

                transaction_iterator = pending_event_transactions_.erase(transaction_iterator);

                continue;
            }

            // The Logger appended the event, but Registry state cannot
            // safely be changed. Retain this as a terminal coordination issue.
            transaction.latest_issue = RestrictionEventTransactionIssue::STATE_CONFLICT;

            result.unresolved_transactions.push_back(
                RestrictionEventTransactionResolution
                {
                    event_id,
                    transaction.restriction_id,
                    RestrictionEventTransactionIssue::STATE_CONFLICT
                }
            );

            ++transaction_iterator;
            continue;
        }

        // Map all non-appended completion states.
        RestrictionEventTransactionIssue current_issue = RestrictionEventTransactionIssue::OUTCOME_UNKNOWN;

        switch (completion_status)
        {
            case EventCompletionStatus::PENDING:
                current_issue = RestrictionEventTransactionIssue::PENDING;
                break;

            case EventCompletionStatus::OUTCOME_UNKNOWN:
                current_issue = RestrictionEventTransactionIssue::OUTCOME_UNKNOWN;
                break;

            case EventCompletionStatus::NOT_FOUND:
                current_issue = RestrictionEventTransactionIssue::EVENT_NOT_FOUND;
                break;

            case EventCompletionStatus::TERMINAL_FAILURE:
                current_issue = RestrictionEventTransactionIssue::TERMINAL_FAILURE;
                break;

            case EventCompletionStatus::APPENDED:
                // Already handled above.
                break;
        }

        transaction.latest_issue = current_issue;

        result.unresolved_transactions.push_back(RestrictionEventTransactionResolution
            {
                event_id,
                transaction.restriction_id,
                current_issue
            }
        );

        ++transaction_iterator;
    }

    return result;
}

} // namespace runtime
