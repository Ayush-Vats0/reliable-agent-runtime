#ifndef RESTRICTION_RECORD_HPP
#define RESTRICTION_RECORD_HPP

#include <cstdint>
#include <optional>
#include <string>

#include "runtime/common/time_point.hpp"
#include "runtime/restriction_registry/restriction_id.hpp"
#include "runtime/restriction_registry/restriction_type.hpp"
#include "runtime/restriction_registry/restriction_status.hpp"
#include "runtime/restriction_registry/restriction_snapshot.hpp"

namespace runtime
{

class RestrictionRegistry;

class RestrictionRecord
{
private:

    // Immutable identity and registration metadata.
    RestrictionId restriction_id;
    RestrictionType restriction_type;
    TimePoint created_at;
    std::optional<TimePoint> expires_at;
    std::string activation_reason;

    // Registry-controlled state.
    RestrictionStatus status;
    std::uint64_t version;

    // Only RestrictionRegistry can construct and mutate records.
    RestrictionRecord(
        const RestrictionId& restriction_id,
        RestrictionType restriction_type,
        TimePoint created_at,
        const std::optional<TimePoint>& expires_at,
        const std::string& activation_reason
    );

    // Internal consistency validation.
    bool isConsistent() const noexcept;

    // Lifecycle transition validation.
    bool canTransitionTo(RestrictionStatus requested_status) const noexcept;

    // Applies a previously validated transition.
    void commitTransition(RestrictionStatus requested_status) noexcept;

    // Produces a detached snapshot.
    RestrictionSnapshot createSnapshot() const;

    friend class RestrictionRegistry;

public:

    RestrictionRecord() = delete;

    RestrictionRecord(const RestrictionRecord&) = delete;
    RestrictionRecord& operator=(const RestrictionRecord&) = delete;

    RestrictionRecord(RestrictionRecord&&) noexcept = default;
    RestrictionRecord& operator=(RestrictionRecord&&) = delete;

};

}

#endif
