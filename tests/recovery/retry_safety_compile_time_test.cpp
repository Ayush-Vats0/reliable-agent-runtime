#include <type_traits>

#include "runtime/recovery/retry_safety.hpp"

namespace
{

using namespace runtime::recovery;

static_assert(std::is_enum_v<RetrySafety>,"RetrySafety must remain an enum.");

static_assert(static_cast<int>(RetrySafety::NOT_ESTABLISHED) == 0, "NOT_ESTABLISHED must remain the conservative default value.");

static_assert(static_cast<int>(RetrySafety::SAFE) == 1, "SAFE value must remain stable.");

static_assert(static_cast<int>(RetrySafety::UNSAFE) == 2, "UNSAFE value must remain stable.");

static_assert(RetrySafety::NOT_ESTABLISHED != RetrySafety::SAFE, "An unestablished safety assessment must never equal SAFE.");

}
