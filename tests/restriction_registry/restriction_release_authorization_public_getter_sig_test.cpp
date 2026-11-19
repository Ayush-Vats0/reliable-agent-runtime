#include "runtime/restriction_registry/restriction_release_authorization.hpp"

#include <cstdint>
#include <string>
#include <type_traits>
#include <utility>

namespace runtime::tests
{

using ReleaseAuthorization = RestrictionReleaseAuthorization;

static_assert(std::is_same_v<decltype(std::declval<const ReleaseAuthorization&>().getRestrictionId()),const RestrictionId&>);

static_assert(std::is_same_v<decltype(std::declval<const ReleaseAuthorization&>().getRestrictionType()),RestrictionType>);

static_assert(std::is_same_v<decltype(std::declval<const ReleaseAuthorization&>().getExpectedVersion()),std::uint64_t>);

static_assert(std::is_same_v<decltype(std::declval<const ReleaseAuthorization&>().getReleaseReason()),const std::string&>);

static_assert(noexcept(std::declval<const ReleaseAuthorization&>().getRestrictionId()));

static_assert(noexcept(std::declval<const ReleaseAuthorization&>().getRestrictionType()));

static_assert(noexcept(std::declval<const ReleaseAuthorization&>().getExpectedVersion()));

static_assert(noexcept(std::declval<const ReleaseAuthorization&>().getReleaseReason()));

static_assert(noexcept(std::declval<ReleaseAuthorization&>().tryConsume()));

} // namespace runtime::tests

