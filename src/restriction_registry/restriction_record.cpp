#include "runtime/restriction_registry/restriction_record.hpp"

#include <stdexcept>

namespace runtime
{

namespace
{

bool containsNonWhitespace(const std::string& value) noexcept
{
    for (char character : value)
    {
        if (character != ' '  && character != '\t' && character != '\n' && character != '\r' && character != '\f' && character != '\v')
        {
            return true;
        }
    }

    return false;
}

bool isValidRestrictionType(RestrictionType type) noexcept
{
    switch (type)
    {
        case RestrictionType::UNRESOLVED_OPERATION:
        case RestrictionType::EXECUTOR_HEALTH:
        case RestrictionType::COOLDOWN:
        case RestrictionType::OTHER_POLICY:
        case RestrictionType::RUNTIME_COORDINATION:
            return true;
    }

    return false;
}

bool isValidRestrictionStatus(RestrictionStatus status) noexcept
{
    switch (status)
    {
        case RestrictionStatus::ACTIVE:
        case RestrictionStatus::RELEASED:
        case RestrictionStatus::EXPIRED:
            return true;
    }

    return false;
}

bool hasValidExpirationMetadata(RestrictionType type, const std::optional<TimePoint>& expires_at) noexcept
{
    switch (type)
    {
        case RestrictionType::UNRESOLVED_OPERATION:
        case RestrictionType::EXECUTOR_HEALTH:
        case RestrictionType::RUNTIME_COORDINATION:
            return !expires_at.has_value();

        case RestrictionType::COOLDOWN:
            return expires_at.has_value();

        case RestrictionType::OTHER_POLICY:
            return true;
    }

    return false;
}

}

// Constructor

RestrictionRecord::RestrictionRecord(const RestrictionId& restriction_id, RestrictionType restriction_type, TimePoint created_at,
    const std::optional<TimePoint>& expires_at,
    const std::string& activation_reason
)
    : restriction_id(restriction_id),
      restriction_type(restriction_type),
      created_at(created_at),
      expires_at(expires_at),
      activation_reason(activation_reason),
      status(RestrictionStatus::ACTIVE),
      version(1)
{
    if (!isConsistent())
    {
        throw std::invalid_argument("Invalid RestrictionRecord construction");
    }
}

// Internal consistency validation

bool RestrictionRecord::isConsistent() const noexcept
{
    if (restriction_id.getValue().empty())
    {
        return false;
    }

    if (!isValidRestrictionType(restriction_type))
    {
        return false;
    }

    if (!isValidRestrictionStatus(status))
    {
        return false;
    }

    if (version == 0)
    {
        return false;
    }

    if (!containsNonWhitespace(activation_reason))
    {
        return false;
    }

    if (expires_at.has_value() && expires_at.value() <= created_at)
    {
        return false;
    }

    if (!hasValidExpirationMetadata(restriction_type, expires_at))
    {
        return false;
    }

    return true;
}

// Lifecycle transition validation

bool RestrictionRecord::canTransitionTo(RestrictionStatus requested_status) const noexcept
{
    if (!isConsistent())
    {
        return false;
    }

    if (status != RestrictionStatus::ACTIVE)
    {
        return false;
    }

    return requested_status == RestrictionStatus::RELEASED || requested_status == RestrictionStatus::EXPIRED;
}

// Controlled transition commitment

void RestrictionRecord::commitTransition(RestrictionStatus requested_status) noexcept
{
    status = requested_status;
    ++version;
}

// Detached snapshot generation

RestrictionSnapshot RestrictionRecord::createSnapshot() const
{
    return RestrictionSnapshot
    {
        restriction_id,
        restriction_type,
        status,
        created_at,
        expires_at,
        version,
        activation_reason
    };
}

}

