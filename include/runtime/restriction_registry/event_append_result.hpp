#ifndef EVENT_APPEND_RESULT_HPP
#define EVENT_APPEND_RESULT_HPP

namespace runtime
{

enum class EventAppendResult
{
    APPENDED,
    REJECTED_BY_POLICY,
    INVALID_EVENT
};

} // namespace runtime

#endif
