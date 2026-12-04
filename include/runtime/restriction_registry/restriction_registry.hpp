#ifndef RESTRICTION_REGISTRY_HPP
#define RESTRICTION_REGISTRY_HPP

#include "runtime/clock/clock.hpp"

#include "runtime/event_logger/event_submission_service.hpp"
#include "runtime/event_logger/event_completion_source.hpp"
#include "runtime/restriction_registry/restriction_event_transaction_resolution_result.hpp"
#include "runtime/restriction_registry/restriction_record.hpp"
#include "runtime/restriction_registry/restriction_snapshot.hpp"
#include "runtime/restriction_registry/restriction_query.hpp"
#include "runtime/restriction_registry/restriction_assessment_result.hpp"
#include "runtime/restriction_registry/restriction_activation_authorization.hpp"
#include "runtime/restriction_registry/restriction_release_authorization.hpp"
#include "runtime/restriction_registry/restriction_registration_result.hpp"
#include "runtime/restriction_registry/restriction_release_result.hpp"
#include "runtime/restriction_registry/restriction_id.hpp"
#include "runtime/event_logger/pending_event.hpp"

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <optional>
#include <vector>

namespace runtime
{

class RestrictionRegistry
{
public:
    RestrictionRegistry(IClock& clock, IEventSubmissionService& event_submission_service, IEventCompletionSource& event_completion_source);

    RestrictionRegistry() = delete;

    RestrictionRegistry(const RestrictionRegistry&) = delete;

    RestrictionRegistry& operator=(const RestrictionRegistry&) = delete;

    RestrictionRegistry(RestrictionRegistry&&) = delete;

    RestrictionRegistry& operator=(RestrictionRegistry&&) = delete;

    ~RestrictionRegistry() = default;

    RestrictionRegistrationResult registerRestriction(RestrictionActivationAuthorization& authorization);

    RestrictionReleaseResult releaseRestriction(RestrictionReleaseAuthorization& authorization);

    std::optional<RestrictionSnapshot> getRestriction(const RestrictionId& restriction_id) const;

    std::vector<RestrictionSnapshot> queryRestrictions(const RestrictionQuery& criteria) const;

    RestrictionAssessmentResult assessRestrictions();

    [[nodiscard]]
    RestrictionEventTransactionResolutionResult resolvePendingEventTransactions();

private:

     enum class RestrictionEventTransactionKind
    {
        REGISTRATION,
        RELEASE,
        EXPIRATION
    };

    struct PendingRestrictionEventTransaction
    {
        PendingEvent event;
        RestrictionId restriction_id;
        RestrictionEventTransactionKind kind;
        std::optional<RestrictionEventTransactionIssue> latest_issue;

        // Present only for a registration transaction.
        std::optional<RestrictionRecord> candidate_record;

        // Present for release and expiration transactions.
        // Registration has no prior record or prior version.
        std::optional<RestrictionStatus> expected_prior_status;
        std::optional<std::uint64_t> expected_prior_version;

        RestrictionStatus target_status;

        PendingRestrictionEventTransaction(PendingEvent pending_event, RestrictionId affected_restriction_id, RestrictionEventTransactionKind transaction_kind,
               std::optional<RestrictionRecord> candidate, std::optional<RestrictionStatus> prior_status, std::optional<std::uint64_t> prior_version,
               RestrictionStatus requested_target_status, std::optional<RestrictionEventTransactionIssue> latest_transaction_issue)
               : event(std::move(pending_event)), restriction_id(std::move(affected_restriction_id)), kind(transaction_kind),
                 latest_issue(std::move(latest_transaction_issue)), candidate_record(std::move(candidate)), expected_prior_status(prior_status),
                 expected_prior_version(prior_version), target_status(requested_target_status)
       {
       }

        PendingRestrictionEventTransaction(const PendingRestrictionEventTransaction&) = delete;

        PendingRestrictionEventTransaction& operator=(const PendingRestrictionEventTransaction&) = delete;

        PendingRestrictionEventTransaction(PendingRestrictionEventTransaction&&) = default;

        PendingRestrictionEventTransaction& operator=(PendingRestrictionEventTransaction&&) = delete;
    };

    IClock& clock_;

    IEventSubmissionService& event_submission_service_;

    IEventCompletionSource& event_completion_source_;

    std::vector<RestrictionRecord> records_;

    // Keyed by the immutable Event ID value.
    // Owns every accepted event transaction until its Registry
    // state transition is confirmed or its terminal issue is handled.
    std::map<std::string, PendingRestrictionEventTransaction> pending_event_transactions_;

    [[nodiscard]]
    bool hasTransactionForRestriction(const RestrictionId& restriction_id) const noexcept;
};

} // namespace runtime

#endif
