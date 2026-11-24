#include "runtime/common/action_intent.hpp"

#include <memory>
#include <type_traits>
#include <utility>

using runtime::ActionIntent;
using runtime::ActionPayload;
using runtime::ExpectedOutcome;

// The common payload contracts must remain abstract.
static_assert(std::is_abstract_v<ActionPayload>);
static_assert(std::is_abstract_v<ExpectedOutcome>);

// The common request envelope must not be extended through inheritance.
static_assert(std::is_final_v<ActionIntent>);

// ActionIntent supports construction by copying and moving.
static_assert(std::is_copy_constructible_v<ActionIntent>);
static_assert(std::is_move_constructible_v<ActionIntent>);

// Assignment is intentionally disabled.
static_assert(!std::is_copy_assignable_v<ActionIntent>);
static_assert(!std::is_move_assignable_v<ActionIntent>);

// Verify the public accessor contracts.
static_assert(std::is_same_v<decltype(std::declval<const ActionIntent&>().actionPayload()), const std::shared_ptr<const ActionPayload>&>);

static_assert(std::is_same_v<decltype(std::declval<const ActionIntent&>().expectedOutcome()), const std::shared_ptr<const ExpectedOutcome>&>);

