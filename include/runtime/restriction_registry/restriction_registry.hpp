#ifndef RESTRICTION_REGISTRY_HPP
#define RESTRICTION_REGISTRY_HPP

#include "runtime/clock/clock.hpp"

#include "runtime/restriction_registry/event_appender.hpp"
#include "runtime/restriction_registry/restriction_record.hpp"
#include "runtime/restriction_registry/restriction_snapshot.hpp"
#include "runtime/restriction_registry/restriction_query.hpp"
#include "runtime/restriction_registry/restriction_assessment_result.hpp"
#include "runtime/restriction_registry/restriction_activation_authorization.hpp"
#include "runtime/restriction_registry/restriction_release_authorization.hpp"
#include "runtime/restriction_registry/restriction_registration_result.hpp"
#include "runtime/restriction_registry/restriction_release_result.hpp"
#include "runtime/restriction_registry/restriction_id.hpp"

#include <optional>
#include <vector>

namespace runtime
{

class RestrictionRegistry
{
public:
    RestrictionRegistry(IClock& clock, IEventAppender& event_appender);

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

private:
    IClock& clock_;
    IEventAppender& event_appender_;

    std::vector<RestrictionRecord> records_;
};

} // namespace runtime

#endif
