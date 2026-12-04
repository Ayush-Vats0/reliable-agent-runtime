#ifndef RESTRICTION_EXPIRATION_ISSUE_HPP
#define RESTRICTION_EXPIRATION_ISSUE_HPP

#include "runtime/common/event_id.hpp"
#include "runtime/restriction_registry/restriction_id.hpp"
#include "runtime/restriction_registry/restriction_event_transaction_issue.hpp"

namespace runtime
{

struct RestrictionExpirationIssue
{
    RestrictionId restriction_id;
    EventId event_id;
    RestrictionEventTransactionIssue issue;
};

} // namespace runtime

#endif
