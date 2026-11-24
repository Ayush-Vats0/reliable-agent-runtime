#pragma once

#include <cstdint>

namespace runtime::warehouse
{

enum class WarehouseActionType : std::uint8_t
{
    INSPECT_INVENTORY,
    RECEIVE_STOCK,
    PICK_STOCK,
    TRANSFER_STOCK
};

} // namespace runtime::warehouse

