#include "runtime/restriction_registry/restriction_activation_authorization.hpp"

#include <type_traits>

namespace runtime::tests {

using Authorization = RestrictionActivationAuthorization;

// Construction restrictions
static_assert(!std::is_default_constructible_v<Authorization>);

// Copy restrictions
static_assert(!std::is_copy_constructible_v<Authorization>);
static_assert(!std::is_copy_assignable_v<Authorization>);

// Move restrictions
static_assert(!std::is_move_constructible_v<Authorization>);
static_assert(!std::is_move_assignable_v<Authorization>);

// Destructor accessibility
static_assert(std::is_destructible_v<Authorization>);

} // namespace runtime::tests
