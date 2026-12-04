#ifndef IN_MEMORY_EVENT_STORAGE_HPP
#define IN_MEMORY_EVENT_STORAGE_HPP

#include "runtime/event_logger/event_storage.hpp"
#include "runtime/event_logger/event_history_reader.hpp"

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

namespace runtime
{

class InMemoryEventStorage final : public IEventStorage, public IEventHistoryReader
{
private:
    // Authoritative append-only history, ordered by commit.
    std::vector<EventRecord> records_;

    // Event ID -> index in records_.
    std::unordered_map<std::string, std::size_t> event_id_to_index_;

public:
    InMemoryEventStorage() = default;

    InMemoryEventStorage(const InMemoryEventStorage&) = delete;
    InMemoryEventStorage& operator=(const InMemoryEventStorage&) = delete;

    [[nodiscard]]
    StorageAppendResult append(const EventRecord& candidate) override;

    [[nodiscard]]
    StoredEventQueryResult query(const PendingEvent& expected_event) const override;

    [[nodiscard]]
    EventHistorySnapshot getSnapshot() const override;
};

} // namespace runtime

#endif // IN_MEMORY_EVENT_STORAGE_HPP
