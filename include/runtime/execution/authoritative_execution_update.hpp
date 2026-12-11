#pragma once

#include <utility>

#include "runtime/execution/execution_result.hpp"

namespace runtime::execution
{

class EnvironmentExecutionPort;

class AuthoritativeExecutionUpdate final
{
public:
    AuthoritativeExecutionUpdate(const AuthoritativeExecutionUpdate&) = default;
    AuthoritativeExecutionUpdate(AuthoritativeExecutionUpdate&&) noexcept = default;

    AuthoritativeExecutionUpdate& operator=(const AuthoritativeExecutionUpdate&) = delete;
    AuthoritativeExecutionUpdate& operator=(AuthoritativeExecutionUpdate&&) = delete;

    [[nodiscard]]
    const ExecutionResult& result() const noexcept
    {
        return result_;
    }

private:
    friend class EnvironmentExecutionPort;

    explicit AuthoritativeExecutionUpdate(ExecutionResult result) : result_(std::move(result))
    {
    }

    ExecutionResult result_;
};

} // namespace runtime::execution
