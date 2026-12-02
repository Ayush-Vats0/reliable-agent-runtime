#ifndef EXECUTION_AUTHORIZATION_INTENT_EVENT_HPP
#define EXECUTION_AUTHORIZATION_INTENT_EVENT_HPP

#include "runtime/operation/operation_id.hpp"
#include "runtime/operation/attempt_id.hpp"

#include <cstdint>

namespace runtime
{

struct ExecutionAuthorizationIntentEvent
{
    OperationId operation_id;
    AttemptId attempt_id;
    std::uint32_t attempt_number;
};

} // namespace runtime

#endif // EXECUTION_AUTHORIZATION_INTENT_EVENT_HPP

