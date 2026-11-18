#include "runtime/restriction_registry/restriction_activation_authorization.hpp"

#include <utility>

namespace runtime {

RestrictionActivationAuthorization::RestrictionActivationAuthorization(
    RestrictionId restriction_id,
    RestrictionType restriction_type,
    std::optional<TimePoint> expires_at,
    std::string activation_reason)
    : restriction_id_(std::move(restriction_id)),
      restriction_type_(restriction_type),
      expires_at_(std::move(expires_at)),
      activation_reason_(std::move(activation_reason))
{
}

const RestrictionId& RestrictionActivationAuthorization::getRestrictionId() const noexcept
{
    return restriction_id_;
}

RestrictionType RestrictionActivationAuthorization::getRestrictionType() const noexcept
{
    return restriction_type_;
}

const std::optional<TimePoint>& RestrictionActivationAuthorization::getExpiresAt() const noexcept
{
    return expires_at_;
}

const std::string& RestrictionActivationAuthorization::getActivationReason() const noexcept
{
    return activation_reason_;
}

bool RestrictionActivationAuthorization::tryConsume() noexcept
{
    if (consumed_)
    {
        return false;
    }

    consumed_ = true;
    return true;
}

} // namespace runtime

