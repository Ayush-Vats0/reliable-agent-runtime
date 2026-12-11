#include "runtime/runtime_controller/late_resolution_result.hpp"

#include <cstdint>
#include <type_traits>
#include <utility>

using runtime::LateResolutionReason;
using runtime::LateResolutionResult;
using runtime::LateResolutionStatus;

static_assert(std::is_enum_v<LateResolutionReason>);

static_assert(std::is_same_v<std::underlying_type_t<LateResolutionReason>, std::uint8_t>);

static_assert(std::is_enum_v<LateResolutionStatus>);

static_assert(std::is_aggregate_v<LateResolutionResult>);

static_assert(std::is_same_v<decltype(std::declval<LateResolutionResult>().reason), LateResolutionReason>);
