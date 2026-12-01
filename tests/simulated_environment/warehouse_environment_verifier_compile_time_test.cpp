#include "runtime/simulated_environment/warehouse_environment_verifier.hpp"

#include <memory>
#include <type_traits>

namespace runtime::warehouse::tests
{

using Verifier = WarehouseEnvironmentVerifier;
using BaseVerifier = runtime::verification::EnvironmentVerifier;

static_assert(std::is_base_of_v<BaseVerifier, Verifier>, "WarehouseEnvironmentVerifier must implement EnvironmentVerifier");

static_assert(std::is_final_v<Verifier>, "WarehouseEnvironmentVerifier must be final");

static_assert(std::is_default_constructible_v<Verifier>, "WarehouseEnvironmentVerifier must be default constructible");

static_assert(!std::is_copy_constructible_v<Verifier>, "WarehouseEnvironmentVerifier must not be copy constructible");

static_assert(!std::is_move_constructible_v<Verifier>, "WarehouseEnvironmentVerifier must not be move constructible");

static_assert(!std::is_copy_assignable_v<Verifier>, "WarehouseEnvironmentVerifier must not be copy assignable");

static_assert(!std::is_move_assignable_v<Verifier>, "WarehouseEnvironmentVerifier must not be move assignable");

using VerifySignature = runtime::verification::VerificationResult (Verifier::*)(const runtime::OperationId&, const runtime::AttemptId&,
        const runtime::common::ValidatedExpectedOutcome&, const std::shared_ptr<const runtime::execution::ExecutionEvidence>&) const;

static_assert(std::is_same_v<decltype(static_cast<VerifySignature>(&Verifier::verify)), VerifySignature>,
        "WarehouseEnvironmentVerifier::verify signature must match the contract");

} // namespace runtime::warehouse::tests
