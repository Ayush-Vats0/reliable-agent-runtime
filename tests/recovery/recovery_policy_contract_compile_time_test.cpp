#include <cstdint>
#include <type_traits>
#include "runtime/recovery/recovery_failure_class.hpp"
#include "runtime/recovery/retry_safety.hpp"
#include "runtime/recovery/recovery_policy_configuration.hpp"
#include "runtime/recovery/recovery_policy_configuration_validation_result.hpp"
#include "runtime/recovery/recovery_policy_configuration_validator.hpp"
#include "runtime/recovery/recovery_decision_context.hpp"
#include "runtime/recovery/recovery_decision.hpp"
#include "runtime/recovery/recovery_policy.hpp"

namespace
{

using namespace runtime::recovery;

// Foundational enum contracts.

static_assert(std::is_enum_v<RecoveryFailureClass>, "RecoveryFailureClass must remain an enum.");

static_assert(std::is_enum_v<RetrySafety>, "RetrySafety must remain an enum.");

static_assert(RetrySafety::NOT_ESTABLISHED != RetrySafety::SAFE, "Unestablished retry safety must never equal SAFE.");

// Configuration contracts.

static_assert(std::is_constructible_v<RecoveryPolicyConfiguration, std::uint32_t>, "RecoveryPolicyConfiguration must accept a maximum-attempt count.");

static_assert(std::is_same_v<decltype(std::declval<const RecoveryPolicyConfiguration&>().maximumAttempts()), std::uint32_t>, "maximumAttempts() must return uint32_t."
);

// Decision context contracts.

static_assert(std::is_constructible_v<RecoveryDecisionContext, RecoveryFailureClass, RetrySafety, std::uint32_t>,
    "RecoveryDecisionContext must accept all required decision inputs.");

// Decision contracts.

static_assert(std::is_enum_v<RecoveryDecisionType>, "RecoveryDecisionType must remain an enum.");

static_assert(std::is_enum_v<RecoveryDecisionReason>, "RecoveryDecisionReason must remain an enum.");

static_assert(!std::is_constructible_v<RecoveryDecision, RecoveryDecisionType, RecoveryDecisionReason>,
    "RecoveryDecision must not expose unrestricted public construction.");

// Validator signature.

using ConfigurationValidatorSignature = RecoveryPolicyConfigurationValidationResult (*)(const RecoveryPolicyConfiguration&);

static_assert(std::is_same_v<decltype(&RecoveryPolicyConfigurationValidator::validate), ConfigurationValidatorSignature>,
    "Recovery configuration validator signature must remain stable.");

// Recovery Policy signatures.

using RecoveryPolicyConstructorSignature = void (RecoveryPolicy::*)(const RecoveryPolicyConfiguration&);

using RecoveryPolicyEvaluateSignature = RecoveryDecision (RecoveryPolicy::*)(const RecoveryDecisionContext&) const;

static_assert(std::is_constructible_v<RecoveryPolicy, const RecoveryPolicyConfiguration&>, "RecoveryPolicy must accept its configuration.");

static_assert(std::is_same_v<decltype(&RecoveryPolicy::evaluate), RecoveryPolicyEvaluateSignature>, "RecoveryPolicy::evaluate signature must remain stable.");

}
