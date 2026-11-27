#ifndef EVENT_ID_PROVIDER_HPP
#define EVENT_ID_PROVIDER_HPP

#include "runtime/common/event_id.hpp"

namespace runtime
{

class IEventIdProvider
{
public:
    virtual ~IEventIdProvider() = default;

    [[nodiscard]]
    virtual EventId nextEventId() = 0;
};

} // namespace runtime

#endif // EVENT_ID_PROVIDER_HPP

