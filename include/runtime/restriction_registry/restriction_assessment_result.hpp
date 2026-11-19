#ifndef RESTRICTION_ASSESSMENT_RESULT_HPP
#define RESTRICTION_ASSESSMENT_RESULT_HPP

#include "runtime/restriction_registry/restriction_assessment.hpp"
#include "runtime/restriction_registry/restriction_expiration_failure.hpp"

#include <vector>

namespace runtime
{

struct RestrictionAssessmentResult
{
    RestrictionAssessment assessment;
    std::vector<RestrictionExpirationFailure> expiration_failures;
};

} // namespace runtime

#endif
