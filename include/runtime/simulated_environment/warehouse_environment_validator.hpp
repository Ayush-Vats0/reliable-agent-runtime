#pragma once

#include "runtime/common/action_intent.hpp"
#include "runtime/common/validated_action.hpp"

#include "runtime/environment/environment_validator.hpp"
#include "runtime/environment/request_validation_result.hpp"
#include "runtime/environment/precondition_check_result.hpp"

namespace runtime::warehouse
{

class WarehouseSimulator;

class WarehouseEnvironmentValidator final
    : public runtime::environment::EnvironmentValidator
{
public:
    explicit WarehouseEnvironmentValidator(const WarehouseSimulator& simulator) noexcept;

    runtime::environment::RequestValidationResult validateRequest(const runtime::ActionIntent& intent) const override;

    runtime::environment::PreconditionsCheckResult checkPreconditions(const runtime::common::ValidatedAction& action) const override;

private:
    const WarehouseSimulator& simulator_;
};

} // namespace runtime::warehouse

