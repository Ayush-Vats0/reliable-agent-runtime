#ifndef LIFECYCLE_AUTHORIZATION_HPP
#define LIFECYCLE_AUTHORIZATION_HPP

#include "operation_id.hpp"
#include "lifecycle_state.hpp"
#include "operation_failure_kind.hpp"

#include <optional>
#include <string>

namespace runtime
{

class RuntimeController;
class Operation;

class LifecycleAuthorization
{
private:

    OperationId operation_id;
    LifecycleState expected_state;
    LifecycleState requested_state;

    std::optional<OperationFailureKind> failure_kind;
    std::optional<std::string> failure_detail;

    LifecycleAuthorization(const OperationId& operation_id, LifecycleState expected_state, LifecycleState requested_state,
        std::optional<OperationFailureKind> failure_kind = std::nullopt, std::optional<std::string> failure_detail = std::nullopt
    );

    friend class RuntimeController;
    friend class Operation;

    bool consumed;

public:

    LifecycleAuthorization(const LifecycleAuthorization&) = delete;
    LifecycleAuthorization& operator=(const LifecycleAuthorization&) = delete;

    LifecycleAuthorization(LifecycleAuthorization&&) = delete;
    LifecycleAuthorization& operator=(LifecycleAuthorization&&) = delete;

    const OperationId& getOperationId() const;
    LifecycleState getExpectedState() const;
    LifecycleState getRequestedState() const;

    bool tryConsume();
};

}

#endif
