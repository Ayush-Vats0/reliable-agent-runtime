#ifndef RUNTIME_RECONCILIATION_COORDINATOR_HPP
#define RUNTIME_RECONCILIATION_COORDINATOR_HPP

#include "runtime/clock/clock.hpp"
#include "runtime/execution/action_executor.hpp"

#include "runtime/recovery/reconciliation_configuration.hpp"
#include "runtime/recovery/reconciliation_context.hpp"
#include "runtime/recovery/reconciliation_result.hpp"

namespace runtime::recovery
{

class ReconciliationCoordinator final
{
public:

    ReconciliationCoordinator(
        const ReconciliationConfiguration& configuration,
        runtime::execution::ActionExecutor& action_executor,
        const runtime::IClock& clock
    );

    [[nodiscard]]
    ReconciliationResult reconcile(const ReconciliationContext& context) const;

private:

    ReconciliationConfiguration configuration_;

    runtime::execution::ActionExecutor& action_executor_;
    const runtime::IClock& clock_;
};

}

#endif
