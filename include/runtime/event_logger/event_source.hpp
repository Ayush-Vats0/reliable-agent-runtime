#ifndef EVENT_SOURCE_HPP
#define EVENT_SOURCE_HPP

namespace runtime
{

enum class EventSource
{
    RESTRICTION_REGISTRY,
    OPERATION_REGISTRY,
    RUNTIME_CONTROLLER,
    ACTION_EXECUTOR,
    EVENT_LOGGER
};

} // namespace runtime

#endif // EVENT_SOURCE_HPP
