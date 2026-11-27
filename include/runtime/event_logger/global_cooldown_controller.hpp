#ifndef GLOBAL_COOLDOWN_CONTROLLER_HPP
#define GLOBAL_COOLDOWN_CONTROLLER_HPP

#include "runtime/event_logger/cooldown_controller.hpp"

#include <optional>

namespace runtime
{

class GlobalCooldownController final
    : public ICooldownController
{
public:
    using CooldownDuration = MonotonicTimePoint::duration;

private:
    const CooldownDuration cooldown_duration_;

    std::optional<MonotonicTimePoint> cooldown_until_;

public:
    explicit GlobalCooldownController(CooldownDuration cooldown_duration);

    GlobalCooldownController(const GlobalCooldownController&) = delete;

    GlobalCooldownController& operator=(const GlobalCooldownController&) = delete;

    [[nodiscard]]
    bool isAttemptPermitted(MonotonicTimePoint now) const override;

    void activate(MonotonicTimePoint now) override;
};

} // namespace runtime

#endif // GLOBAL_COOLDOWN_CONTROLLER_HPP
