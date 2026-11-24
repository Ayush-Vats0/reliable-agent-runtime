#pragma once

#include "runtime/common/expected_outcome.hpp"

namespace runtime::warehouse
{

class WarehouseExpectedOutcome : public runtime::ExpectedOutcome
{
public:
    ~WarehouseExpectedOutcome() override = default;

protected:
    WarehouseExpectedOutcome() = default;
};

} // namespace runtime::warehouse

