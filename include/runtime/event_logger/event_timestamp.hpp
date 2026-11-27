#ifndef EVENT_TIMESTAMP_HPP
#define EVENT_TIMESTAMP_HPP

#include <chrono>

namespace runtime
{

using EventTimestamp = std::chrono::system_clock::time_point;

using MonotonicTimePoint = std::chrono::steady_clock::time_point;

} // namespace runtime

#endif // EVENT_TIMESTAMP_HPP
