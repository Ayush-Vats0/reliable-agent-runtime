#ifndef EVENT_APPENDER_HPP
#define EVENT_APPENDER_HPP

#include "runtime/common/event_id.hpp"
#include "runtime/restriction_registry/event_append_result.hpp"
#include "runtime/restriction_registry/restriction_registry_event.hpp"

namespace runtime
{

class IEventAppender
{
public:
    virtual ~IEventAppender() = default;

    virtual EventId generateEventId() = 0;

    virtual EventAppendResult append(
        const RestrictionRegistryEvent& event) = 0;
};

} // namespace runtime

#endif
