#pragma once

#include <string>
#include <utility>

namespace runtime::common {

class ActionTypeId final {
public:
    explicit ActionTypeId(std::string value) : value_(std::move(value)) {}

    [[nodiscard]]
    const std::string& value() const noexcept {return value_;}

    [[nodiscard]]
    bool isValid() const noexcept {return !value_.empty();}

    friend bool operator==(const ActionTypeId& lhs, const ActionTypeId& rhs) noexcept {return lhs.value_ == rhs.value_;}

    friend bool operator!=(const ActionTypeId& lhs, const ActionTypeId& rhs) noexcept {return !(lhs == rhs);}

private:
    std::string value_;
};

} // namespace runtime::common

