#pragma once

#include "runtime/common/policy_context.hpp"
#include "runtime/common/validated_action.hpp"
#include "runtime/common/validated_expected_outcome.hpp"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace runtime::environment {

enum class RequestValidationStatus {
    VALID,
    REJECTED,
    ERROR
};

struct RequestValidationResult final {RequestValidationStatus status{RequestValidationStatus::ERROR};

    std::shared_ptr<const runtime::common::ValidatedAction> validated_action{};

    std::shared_ptr<const runtime::common::ValidatedExpectedOutcome> validated_expected_outcome{};

    std::optional<runtime::common::PolicyContext> policy_context{};

    std::vector<std::string> reason_codes{};
};

} // namespace runtime::environment

