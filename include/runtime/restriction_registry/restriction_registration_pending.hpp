#ifndef RESTRICTION_REGISTRATION_PENDING_HPP
#define RESTRICTION_REGISTRATION_PENDING_HPP

#include "runtime/common/event_id.hpp"
#include "runtime/restriction_registry/restriction_id.hpp"
#include "runtime/restriction_registry/restriction_event_transaction_issue.hpp"

namespace runtime
{

struct RestrictionRegistrationPending
{
    RestrictionId restriction_id;
    EventId event_id;
    RestrictionEventTransactionIssue issue;
};

} // namespace runtime

#endif // RESTRICTION_REGISTRATION_PENDING_HPP
