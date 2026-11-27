#include "runtime/event_logger/global_cooldown_controller.hpp"

#include <stdexcept>

namespace runtime
{

GlobalCooldownController::GlobalCooldownController(CooldownDuration cooldown_duration) : cooldown_duration_(cooldown_duration)
{
    if (cooldown_duration_ < CooldownDuration::zero())
    {
        throw std::invalid_argument("Cooldown duration cannot be negative");
    }
}

bool GlobalCooldownController::isAttemptPermitted(MonotonicTimePoint now) const
{
    // No cooldown has been activated.
    if (!cooldown_until_.has_value())
    {
        return true;
    }

    // Cooldown expires at the boundary:
    // now == cooldown_until_ means permitted.
    return now >= cooldown_until_.value();
}

void GlobalCooldownController::activate(MonotonicTimePoint now)
{
    const MonotonicTimePoint::duration max_duration = MonotonicTimePoint::max().time_since_epoch();

    // Avoid overflow when adding the configured duration
    // near the maximum representable time point.
    if (cooldown_duration_ > CooldownDuration::zero() && now.time_since_epoch() > max_duration - cooldown_duration_)
    {
        cooldown_until_ = MonotonicTimePoint::max();
        return;
    }

    cooldown_until_ = now + cooldown_duration_;
}

} // namespace runtime
