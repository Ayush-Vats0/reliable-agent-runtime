#pragma once

#include "runtime/common/action_type_id.hpp"

#include <utility>

namespace runtime::common {

class PolicyContext final {
public:
    explicit PolicyContext(ActionTypeId action_type_id) : action_type_id_(std::move(action_type_id)) {}

    [[nodiscard]]
    const ActionTypeId& actionTypeId() const noexcept {return action_type_id_;}

private:
    ActionTypeId action_type_id_;
};

} // namespace runtime::common

