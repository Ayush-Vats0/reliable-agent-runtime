#include "runtime/restriction_registry/restriction_release_authorization.hpp"

#include <stdexcept>
#include <utility>

namespace
{

bool hasMeaningfulReleaseReason(const std::string& reason)
{
    for (unsigned char character : reason)
    {
        if (character != ' '  && character != '\t' && character != '\n' && character != '\r' && character != '\f' && character != '\v')
        {
           return true;
        }
    }

    return false;
}

} //anonymous namespace

namespace runtime
{

RestrictionReleaseAuthorization::RestrictionReleaseAuthorization(
    RestrictionId restriction_id,
    RestrictionType restriction_type,
    std::uint64_t expected_version,
    std::string release_reason)
    : restriction_id_(std::move(restriction_id)),
      restriction_type_(restriction_type),
      expected_version_(expected_version),
      release_reason_(std::move(release_reason)),
      consumed_(false)
{
    if (expected_version_ == 0)
    {
        throw std::invalid_argument("Restriction release authorization requires a non-zero expected version.");
    }

    if (!hasMeaningfulReleaseReason(release_reason_))
    {
        throw std::invalid_argument("Restriction release authorization requires a meaningful release reason.");
    }
}

const RestrictionId& RestrictionReleaseAuthorization::getRestrictionId() const noexcept
{
    return restriction_id_;
}

RestrictionType RestrictionReleaseAuthorization::getRestrictionType() const noexcept
{
    return restriction_type_;
}

std::uint64_t RestrictionReleaseAuthorization::getExpectedVersion() const noexcept
{
    return expected_version_;
}

const std::string& RestrictionReleaseAuthorization::getReleaseReason() const noexcept
{
    return release_reason_;
}

bool RestrictionReleaseAuthorization::tryConsume() noexcept
{
    if (consumed_)
    {
       return false;
    }

    consumed_ = true;
    return true;
}

} //namespace runtime
