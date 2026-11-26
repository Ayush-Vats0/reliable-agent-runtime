#ifndef RUNTIME_RUNTIME_CONTROLLER_HPP
#define RUNTIME_RUNTIME_CONTROLLER_HPP

#include "runtime/runtime_controller/identifier_provider.hpp"

#include "runtime/admission_control/admission_controller.hpp"
#include "runtime/clock/clock.hpp"
#include "runtime/environment/environment_validator.hpp"
#include "runtime/execution/action_executor.hpp"
#include "runtime/operation_registry/operation_registry.hpp"
#include "runtime/restriction_registry/restriction_registry.hpp"
#include "runtime/common/action_intent.hpp"
#include "runtime/runtime_controller/action_processing_result.hpp"

namespace runtime
{

class RuntimeController final
{
public:
    RuntimeController(
        environment::EnvironmentValidator& environment_validator,
        RestrictionRegistry& restriction_registry,
        AdmissionController& admission_controller,
        OperationRegistry& operation_registry,
        execution::ActionExecutor& action_executor,
        IClock& clock,
        IdentifierProvider& identifier_provider
    );

    RuntimeController(const RuntimeController&) = delete;
    RuntimeController& operator=(const RuntimeController&) = delete;

    RuntimeController(RuntimeController&&) = delete;
    RuntimeController& operator=(RuntimeController&&) = delete;

    [[nodiscard]]
    ActionProcessingResult processAction(const ActionIntent& intent);

private:
    environment::EnvironmentValidator& environment_validator_;
    RestrictionRegistry& restriction_registry_;
    AdmissionController& admission_controller_;
    OperationRegistry& operation_registry_;
    execution::ActionExecutor& action_executor_;
    IClock& clock_;
    IdentifierProvider& identifier_provider_;
};

} // namespace runtime

#endif // RUNTIME_RUNTIME_CONTROLLER_HPP
