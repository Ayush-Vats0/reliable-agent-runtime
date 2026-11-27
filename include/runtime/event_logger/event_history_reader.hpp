#ifndef EVENT_HISTORY_READER_HPP
#define EVENT_HISTORY_READER_HPP

#include "runtime/event_logger/event_results.hpp"

namespace runtime
{

class IEventHistoryReader
{
public:
    virtual ~IEventHistoryReader() = default;

    [[nodiscard]]
    virtual EventHistorySnapshot getSnapshot() const = 0;
};

} // namespace runtime

#endif // EVENT_HISTORY_READER_HPP
