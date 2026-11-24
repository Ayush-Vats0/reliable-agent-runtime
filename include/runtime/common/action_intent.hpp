#pragma once

#include "runtime/common/action_payload.hpp"
#include "runtime/common/expected_outcome.hpp"

#include <memory>
#include <utility>

namespace runtime
{

class ActionIntent final
{
public:
    ActionIntent(std::shared_ptr<const ActionPayload> action_payload, std::shared_ptr<const ExpectedOutcome> expected_outcome) noexcept
        : action_payload_(std::move(action_payload)), expected_outcome_(std::move(expected_outcome))
    {
    }

    ActionIntent(const ActionIntent&) = default;
    ActionIntent(ActionIntent&&) noexcept = default;

    ActionIntent& operator=(const ActionIntent&) = delete;
    ActionIntent& operator=(ActionIntent&&) = delete;

    [[nodiscard]]
    const std::shared_ptr<const ActionPayload>& actionPayload() const noexcept
    {
        return action_payload_;
    }

    [[nodiscard]]
    const std::shared_ptr<const ExpectedOutcome>& expectedOutcome() const noexcept
    {
        return expected_outcome_;
    }

private:
    std::shared_ptr<const ActionPayload> action_payload_;
    std::shared_ptr<const ExpectedOutcome> expected_outcome_;
};

} // namespace runtime
