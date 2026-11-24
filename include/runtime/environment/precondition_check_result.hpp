#pragma once

#include <string>
#include <vector>

namespace runtime::environment {

enum class PreconditionsStatus {
    PASS,
    FAIL,
    ERROR
};

struct PreconditionsCheckResult final {
        PreconditionsStatus status{
        PreconditionsStatus::ERROR
    };

    std::vector<std::string> reason_codes{};
};

} // namespace runtime::environment

