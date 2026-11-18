#include <type_traits>

#include "runtime/restriction_registry/restriction_record.hpp"

static_assert(!std::is_default_constructible_v<runtime::RestrictionRecord>);
static_assert(!std::is_copy_constructible_v<runtime::RestrictionRecord>);
static_assert(!std::is_copy_assignable_v<runtime::RestrictionRecord>);
static_assert(std::is_nothrow_move_constructible_v<runtime::RestrictionRecord>);
static_assert(!std::is_move_assignable_v<runtime::RestrictionRecord>);

static_assert(!std::is_constructible_v<runtime::RestrictionRecord, const runtime::RestrictionId&, runtime::RestrictionType, runtime::TimePoint,
    const std::optional<runtime::TimePoint>&,
    const std::string&>);
