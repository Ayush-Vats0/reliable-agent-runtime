#ifndef RESTRICTION_EVENT_TRANSACTION_ISSUE_HPP
#define RESTRICTION_EVENT_TRANSACTION_ISSUE_HPP

namespace runtime
{

enum class RestrictionEventTransactionIssue
{
    SUBMISSION_FAILED,
    INVALID_EVENT,
    EVENT_ID_CONFLICT,
    PENDING,
    OUTCOME_UNKNOWN,
    EVENT_NOT_FOUND,
    TERMINAL_FAILURE,
    STATE_CONFLICT
};

} // namespace runtime

#endif
