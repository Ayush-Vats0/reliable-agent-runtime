#include "runtime/restriction_registry/restriction_release_authorization.hpp"

#include <type_traits>
#include <cstdint>
#include <string>

namespace runtime::tests
{

using ReleaseAuthorization = RestrictionReleaseAuthorization;

// Construction restrictions
static_assert(!std::is_default_constructible_v<ReleaseAuthorization>);

// Copy restrictions
static_assert(!std::is_copy_constructible_v<ReleaseAuthorization>);
static_assert(!std::is_copy_assignable_v<ReleaseAuthorization>);

// Move restrictions
static_assert(!std::is_move_constructible_v<ReleaseAuthorization>);
static_assert(!std::is_move_assignable_v<ReleaseAuthorization>);

// Destructor accessibility
static_assert(std::is_destructible_v<ReleaseAuthorization>);

//Constructor cannot be called publicly
static_assert(!std::is_constructible_v<ReleaseAuthorization, RestrictionId, RestrictionType, std::uint64_t, std::string>);

} // namespace runtime::tests
