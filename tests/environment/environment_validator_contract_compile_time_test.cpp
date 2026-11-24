#include "runtime/common/action_type_id.hpp"
#include "runtime/common/policy_context.hpp"
#include "runtime/common/validated_action.hpp"
#include "runtime/common/validated_expected_outcome.hpp"
#include "runtime/environment/environment_validator.hpp"
#include "runtime/common/action_intent.hpp"

#include <string>
#include <type_traits>

using runtime::common::ActionTypeId;
using runtime::common::PolicyContext;
using runtime::common::ValidatedAction;
using runtime::common::ValidatedExpectedOutcome;
using runtime::environment::EnvironmentValidator;

static_assert(std::is_abstract_v<ValidatedAction>,"ValidatedAction must remain abstract");

static_assert(std::is_abstract_v<ValidatedExpectedOutcome>,"ValidatedExpectedOutcome must remain abstract");

static_assert(std::is_abstract_v<EnvironmentValidator>,"EnvironmentValidator must remain abstract");

static_assert(std::is_constructible_v<ActionTypeId, std::string>,"ActionTypeId must accept a string value");

static_assert(!std::is_default_constructible_v<ActionTypeId>,"ActionTypeId must not have an empty default value");

static_assert(std::is_constructible_v<PolicyContext, ActionTypeId>,"PolicyContext must accept an ActionTypeId");

