#ifndef EVENT_STORAGE_HPP
#define EVENT_STORAGE_HPP

#include "runtime/common/event_id.hpp"
#include "runtime/event_logger/event_results.hpp"
#include "runtime/event_logger/pending_event.hpp"

namespace runtime
{

class IEventStorage
{
public:
    virtual ~IEventStorage() = default;

    [[nodiscard]]
    virtual StorageAppendResult append(const EventRecord& candidate) = 0;

    [[nodiscard]]
    virtual StoredEventQueryResult query(const PendingEvent& expected_event) const = 0;
};

} // namespace runtime

#endif // EVENT_STORAGE_HPP
