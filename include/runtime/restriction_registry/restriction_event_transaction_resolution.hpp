#ifndef RESTRICTION_EVENT_TRANSACTION_RESOLUTION_HPP
#define RESTRICTION_EVENT_TRANSACTION_RESOLUTION_HPP

#include "runtime/common/event_id.hpp"
#include "runtime/restriction_registry/restriction_id.hpp"
#include "runtime/restriction_registry/restriction_event_transaction_issue.hpp"

namespace runtime
{

struct RestrictionEventTransactionResolution
{
    EventId event_id;
    RestrictionId restriction_id;
    RestrictionEventTransactionIssue issue;
};

} // namespace runtime

#endif
