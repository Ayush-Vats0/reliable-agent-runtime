#pragma once

#include "runtime/common/action_payload.hpp"
#include "runtime/simulated_environment/warehouse_action_type.hpp"

namespace runtime::warehouse
{

class WarehouseActionPayload : public runtime::ActionPayload
{
public:
    ~WarehouseActionPayload() override = default;

    [[nodiscard]]
    virtual WarehouseActionType actionType() const noexcept = 0;

protected:
    WarehouseActionPayload() = default;
};

} // namespace runtime::warehouse

