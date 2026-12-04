#ifndef RESTRICTION_ASSESSMENT_RESULT_HPP
#define RESTRICTION_ASSESSMENT_RESULT_HPP

#include "runtime/restriction_registry/restriction_assessment.hpp"
#include "runtime/restriction_registry/restriction_expiration_pending.hpp"
#include "runtime/restriction_registry/restriction_expiration_issue.hpp"
#include "runtime/restriction_registry/restriction_registration_pending.hpp"

#include <vector>

namespace runtime
{

struct RestrictionAssessmentResult
{
    RestrictionAssessment assessment;
    std::vector<RestrictionExpirationPending> pending_expirations;
    std::vector<RestrictionExpirationIssue> expiration_issues;
    std::vector<RestrictionRegistrationPending> pending_registrations;
};

} // namespace runtime

#endif
