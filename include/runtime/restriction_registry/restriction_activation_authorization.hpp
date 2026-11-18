#pragma once

#include "runtime/common/time_point.hpp"
#include "runtime/restriction_registry/restriction_type.hpp"
#include "runtime/restriction_registry/restriction_id.hpp"

#include <optional>
#include <string>

namespace runtime {

class RuntimeController;

class RestrictionActivationAuthorization {
public:
    RestrictionActivationAuthorization(const RestrictionActivationAuthorization&) = delete;

    RestrictionActivationAuthorization& operator=(const RestrictionActivationAuthorization&) = delete;

    RestrictionActivationAuthorization(RestrictionActivationAuthorization&&) = delete;

    RestrictionActivationAuthorization& operator=(RestrictionActivationAuthorization&&) = delete;

    const RestrictionId& getRestrictionId() const noexcept;

    RestrictionType getRestrictionType() const noexcept;

    const std::optional<TimePoint>& getExpiresAt() const noexcept;

    const std::string& getActivationReason() const noexcept;

    bool tryConsume() noexcept;

private:
    RestrictionActivationAuthorization(
        RestrictionId restriction_id,
        RestrictionType restriction_type,
        std::optional<TimePoint> expires_at,
        std::string activation_reason);

    friend class RuntimeController;

    const RestrictionId restriction_id_;
    const RestrictionType restriction_type_;
    const std::optional<TimePoint> expires_at_;
    const std::string activation_reason_;

    bool consumed_{false};
};

} // namespace runtime
