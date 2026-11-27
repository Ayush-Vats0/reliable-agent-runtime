#ifndef COOLDOWN_CONTROLLER_HPP
#define COOLDOWN_CONTROLLER_HPP

#include "runtime/event_logger/event_timestamp.hpp"

namespace runtime
{

class ICooldownController
{
public:
    virtual ~ICooldownController() = default;

    [[nodiscard]]
    virtual bool isAttemptPermitted(MonotonicTimePoint now) const = 0;

    virtual void activate(MonotonicTimePoint now) = 0;
};

} // namespace runtime

#endif // COOLDOWN_CONTROLLER_HPP
