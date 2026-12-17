#ifndef APP_SEQUENTIAL_EVENT_ID_PROVIDER_HPP
#define APP_SEQUENTIAL_EVENT_ID_PROVIDER_HPP

#include "runtime/event_logger/event_id_provider.hpp"
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>

namespace app
{

class SequentialEventIdProvider final
    : public runtime::IEventIdProvider
{
public:
    [[nodiscard]]
    runtime::EventId nextEventId() override
    {
        if (event_counter_ == std::numeric_limits<std::uint64_t>::max())
        {
            throw std::overflow_error("Event identifier sequence exhausted");
        }

        ++event_counter_;

        return runtime::EventId("event-" + std::to_string(event_counter_));
    }

private:
    std::uint64_t event_counter_{0};
};

} // namespace app

#endif // APP_SEQUENTIAL_EVENT_ID_PROVIDER_HPP
