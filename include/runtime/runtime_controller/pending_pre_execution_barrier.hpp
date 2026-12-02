#ifndef PENDING_PRE_EXECUTION_BARRIER_HPP
#define PENDING_PRE_EXECUTION_BARRIER_HPP

#include "runtime/event_logger/pending_event.hpp"
#include "runtime/runtime_controller/pre_execution_barrier_state.hpp"

namespace runtime
{

struct PendingPreExecutionBarrier final
{
    PendingEvent event;

    PreExecutionBarrierState state{PreExecutionBarrierState::SUBMISSION_REQUIRED};
};

} // namespace runtime

#endif // PENDING_PRE_EXECUTION_BARRIER_HPP

