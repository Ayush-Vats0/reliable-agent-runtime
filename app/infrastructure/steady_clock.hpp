#ifndef APP_STEADY_CLOCK_HPP
#define APP_STEADY_CLOCK_HPP

#include "runtime/clock/clock.hpp"

#include <chrono>

namespace app
{

class SteadyClock final : public runtime::IClock
{
public:
    [[nodiscard]]
    runtime::TimePoint now() const override
    {
        return std::chrono::steady_clock::now();
    }
};

} // namespace app

#endif // APP_STEADY_CLOCK_HPP
