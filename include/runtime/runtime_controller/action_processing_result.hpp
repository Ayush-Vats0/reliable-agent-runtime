#ifndef RUNTIME_ACTION_PROCESSING_RESULT_HPP
#define RUNTIME_ACTION_PROCESSING_RESULT_HPP

#include "runtime/runtime_controller/action_processing_status.hpp"
#include "runtime/operation/operation_id.hpp"

#include <optional>
#include <string>
#include <vector>
#include <cstdint>

namespace runtime
{

struct ActionProcessingResult final
{
    ActionProcessingStatus status{ActionProcessingStatus::VALIDATION_ERROR};

    std::optional<OperationId> operation_id{};

    std::vector<std::string> reason_codes{};

    // Minimum time before the next executor-health reassessment.
    // Zero means reassessment is due, not that admission is guaranteed.
    std::optional<std::uint32_t> cooldown_remaining_seconds{};

};

} // namespace runtime

#endif // RUNTIME_ACTION_PROCESSING_RESULT_HPP

