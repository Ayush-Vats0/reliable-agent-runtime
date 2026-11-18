#include "runtime/restriction_registry/restriction_activation_authorization.hpp"
#include <type_traits>
#include <utility>
#include <optional>
#include <string>



namespace runtime::tests {

using Authorization = RestrictionActivationAuthorization;

static_assert(std::is_same_v<decltype(std::declval<const Authorization&>().getRestrictionId()), const RestrictionId&>);
static_assert(std::is_same_v<decltype(std::declval<const Authorization&>().getRestrictionType()), RestrictionType>);
static_assert(std::is_same_v<decltype(std::declval<const Authorization&>().getExpiresAt()), const std::optional<TimePoint>&>);
static_assert(std::is_same_v<decltype(std::declval<const Authorization&>().getActivationReason()), const std::string&>);
static_assert(noexcept(std::declval<Authorization&>().tryConsume()));
}
