#pragma once

#include "runtime/common/action_intent.hpp"
#include "runtime/common/validated_action.hpp"
#include "runtime/environment/precondition_check_result.hpp"
#include "runtime/environment/request_validation_result.hpp"
#include "runtime/common/action_intent.hpp"
#include "runtime/common/validated_action.hpp"

namespace runtime::environment {

class EnvironmentValidator {
public:
    virtual ~EnvironmentValidator() = 0;

    [[nodiscard]]
    virtual RequestValidationResult validateRequest(const runtime::ActionIntent& intent) const = 0;

    [[nodiscard]]
    virtual PreconditionsCheckResult checkPreconditions(const runtime::common::ValidatedAction& action) const = 0;
};

inline EnvironmentValidator::~EnvironmentValidator() = default;

} // namespace runtime::environment

