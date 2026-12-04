#ifndef EVENT_TYPE_HPP
#define EVENT_TYPE_HPP

namespace runtime
{

enum class EventType
{
    RESTRICTION_REGISTERED,
    RESTRICTION_RELEASED,
    RESTRICTION_EXPIRED,
    EXECUTION_AUTHORIZATION_INTENT
};

} // namespace runtime

#endif // EVENT_TYPE_HPP

