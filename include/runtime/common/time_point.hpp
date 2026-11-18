#ifndef TIME_POINT_HPP
#define TIME_POINT_HPP

#include <chrono>

namespace runtime
{

using TimePoint = std::chrono::steady_clock::time_point;

}

#endif

/*
steady_clock is monotonic and suitable for elapsed-time deadlines.



It avoids wall-clock adjustments affecting cooldown expiration.



TimePoint is an alias, not a new class.
*/
