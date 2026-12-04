#include "runtime/event_logger/event_history_reader.hpp"
#include "runtime/event_logger/in_memory_event_storage.hpp"

#include <type_traits>
#include <utility>

namespace runtime
{

static_assert(std::is_abstract_v<IEventHistoryReader>, "IEventHistoryReader must remain an abstract interface");

static_assert(std::has_virtual_destructor_v<IEventHistoryReader>, "IEventHistoryReader must have a virtual destructor");

static_assert(std::is_base_of_v<IEventHistoryReader, InMemoryEventStorage>, "InMemoryEventStorage must implement IEventHistoryReader");

static_assert(!std::is_abstract_v<InMemoryEventStorage>, "InMemoryEventStorage must implement all IEventHistoryReader operations");

static_assert(std::is_same_v<decltype(std::declval<const IEventHistoryReader&>().getSnapshot()), EventHistorySnapshot>,
    "getSnapshot must return EventHistorySnapshot by value");

static_assert(std::is_same_v<decltype(std::declval<const InMemoryEventStorage&>().getSnapshot()), EventHistorySnapshot>,
    "InMemoryEventStorage must expose the history snapshot by value");

static_assert(std::is_base_of_v<IEventStorage, InMemoryEventStorage>, "InMemoryEventStorage must retain its storage interface");

} // namespace runtime
