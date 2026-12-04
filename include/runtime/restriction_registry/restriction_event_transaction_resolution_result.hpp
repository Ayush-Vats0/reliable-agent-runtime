#ifndef RESTRICTION_EVENT_TRANSACTION_RESOLUTION_RESULT_HPP
#define RESTRICTION_EVENT_TRANSACTION_RESOLUTION_RESULT_HPP

#include "runtime/restriction_registry/restriction_event_transaction_resolution.hpp"

#include <vector>

namespace runtime
{

struct RestrictionEventTransactionResolutionResult
{
    std::vector<EventId> committed_event_ids;
    std::vector<RestrictionEventTransactionResolution> unresolved_transactions;
};

} // namespace runtime

#endif
