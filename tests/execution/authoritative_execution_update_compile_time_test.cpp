#include "runtime/execution/authoritative_execution_update.hpp"
#include "runtime/execution/environment_execution_port.hpp"

#include <optional>
#include <type_traits>
#include <utility>

using runtime::execution::AuthoritativeExecutionUpdate;
using runtime::execution::EnvironmentExecutionPort;
using runtime::execution::ExecutionRequest;
using runtime::execution::ExecutionResult;

class TrustedPortProbe final : public EnvironmentExecutionPort
{
public:
    [[nodiscard]]
    static AuthoritativeExecutionUpdate createUpdate(ExecutionResult result)
    {
        return createAuthoritativeUpdate(std::move(result));
    }

    [[nodiscard]]
    ExecutionResult execute(const ExecutionRequest& request) override;

    [[nodiscard]]
    std::optional<ExecutionResult> queryResult(
        const runtime::OperationId& operation_id,
        const runtime::AttemptId& attempt_id) const override;
};

// Ordinary callers cannot construct an authoritative update.
static_assert(!std::is_constructible_v<AuthoritativeExecutionUpdate, ExecutionResult>);

// The trusted adapter boundary can construct the type.
static_assert(std::is_same_v<decltype(TrustedPortProbe::createUpdate (std::declval<ExecutionResult>())), AuthoritativeExecutionUpdate>);

// The wrapper preserves the immutable-result ownership model.
static_assert(std::is_copy_constructible_v<AuthoritativeExecutionUpdate>);
static_assert(std::is_move_constructible_v<AuthoritativeExecutionUpdate>);

static_assert(!std::is_copy_assignable_v<AuthoritativeExecutionUpdate>);
static_assert(!std::is_move_assignable_v<AuthoritativeExecutionUpdate>);
