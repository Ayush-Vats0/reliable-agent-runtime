#include <optional>
#include <type_traits>

#include "runtime/operation/verification_status_update_authorization.hpp"
#include "runtime/operation/verification_outcome_update_result.hpp"
#include "runtime/operation/execution_attempt.hpp"
#include "runtime/operation/operation.hpp"
#include "runtime/operation/execution_attempt_snapshot.hpp"

#include "runtime/operation/operation_id.hpp"
#include "runtime/operation/attempt_id.hpp"
#include "runtime/verification/verification_outcome.hpp"

namespace
{

using namespace runtime;

using Authorization = VerificationStatusUpdateAuthorization;
using Outcome = verification::VerificationOutcome;

// Authorization cannot be constructed by ordinary callers.
static_assert(!std::is_default_constructible_v<Authorization>);

static_assert(!std::is_constructible_v<Authorization, const OperationId&, const AttemptId&, const std::optional<Outcome>&, Outcome>);

// Authorization cannot be copied or moved.
static_assert(!std::is_copy_constructible_v<Authorization>);
static_assert(!std::is_copy_assignable_v<Authorization>);
static_assert(!std::is_move_constructible_v<Authorization>);
static_assert(!std::is_move_assignable_v<Authorization>);

// Verify public getter signatures.
using GetOperationIdSignature = const OperationId& (Authorization::*)() const;
using GetAttemptIdSignature = const AttemptId& (Authorization::*)() const;
using GetExpectedOutcomeSignature = const std::optional<Outcome>& (Authorization::*)() const;
using GetRequestedOutcomeSignature = Outcome (Authorization::*)() const;
using TryConsumeSignature = bool (Authorization::*)();

static_assert(std::is_same_v<decltype(static_cast<GetOperationIdSignature>(&Authorization::getOperationId)), GetOperationIdSignature>);

static_assert(std::is_same_v<decltype(static_cast<GetAttemptIdSignature>(&Authorization::getAttemptId)), GetAttemptIdSignature>);

static_assert(std::is_same_v<decltype(static_cast<GetExpectedOutcomeSignature>(&Authorization::getExpectedOutcome)), GetExpectedOutcomeSignature>);

static_assert(std::is_same_v<decltype(static_cast<GetRequestedOutcomeSignature>(&Authorization::getRequestedOutcome)), GetRequestedOutcomeSignature>);

static_assert(std::is_same_v<decltype(static_cast<TryConsumeSignature>(&Authorization::tryConsume)), TryConsumeSignature>);

// ExecutionAttempt exposes only a const reference to its retained outcome.
using GetVerificationOutcomeSignature = const std::optional<Outcome>& (ExecutionAttempt::*)() const;

static_assert(std::is_same_v<decltype(static_cast<GetVerificationOutcomeSignature>(&ExecutionAttempt::getVerificationOutcome)), GetVerificationOutcomeSignature>);

// Operation exposes the controlled update interface.
using UpdateVerificationOutcomeSignature = VerificationOutcomeUpdateResult (Operation::*)(VerificationStatusUpdateAuthorization&);

static_assert(std::is_same_v<decltype(static_cast<UpdateVerificationOutcomeSignature>(&Operation::tryUpdateVerificationOutcome)), UpdateVerificationOutcomeSignature>);

// Snapshot exposes a detached optional outcome value.
static_assert(std::is_same_v<decltype(ExecutionAttemptSnapshot::verification_outcome), std::optional<Outcome>>);

}
