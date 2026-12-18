#ifndef APP_RUNTIME_APPLICATION_INTERFACE_HPP
#define APP_RUNTIME_APPLICATION_INTERFACE_HPP

#include "runtime/common/action_intent.hpp"
#include "runtime/operation/operation_id.hpp"
#include "runtime/operation/operation_snapshot.hpp"
#include "runtime/runtime_controller/action_processing_result.hpp"
#include "runtime/runtime_controller/advance_pending_operations_result.hpp"
#include "runtime/runtime_controller/runtime_controller.hpp"

#include <optional>

namespace app
{

class RuntimeApplicationInterface final
{
public:
    explicit RuntimeApplicationInterface(
        runtime::RuntimeController& runtime_controller
    ) noexcept
        : runtime_controller_(runtime_controller)
    {
    }

    RuntimeApplicationInterface(const RuntimeApplicationInterface&) = delete;

    RuntimeApplicationInterface& operator=(const RuntimeApplicationInterface&) = delete;

    RuntimeApplicationInterface(RuntimeApplicationInterface&&) = delete;

    RuntimeApplicationInterface& operator=(RuntimeApplicationInterface&&) = delete;

    [[nodiscard]]
    runtime::ActionProcessingResult submitAction(const runtime::ActionIntent& intent)
    {
        return runtime_controller_.processAction(intent);
    }

    [[nodiscard]]
    runtime::AdvancePendingOperationsResult advancePendingOperations()
    {
        return runtime_controller_.advancePendingOperations();
    }

    [[nodiscard]]
    std::optional<runtime::OperationSnapshot> getOperationSnapshot(const runtime::OperationId& operation_id) const
    {
        return runtime_controller_.getOperationResult(operation_id);
    }

private:
    // Non-owning reference. Runtime Controller remains owned by Application.
    runtime::RuntimeController& runtime_controller_;
};

} // namespace app

#endif // APP_RUNTIME_APPLICATION_INTERFACE_HPP
