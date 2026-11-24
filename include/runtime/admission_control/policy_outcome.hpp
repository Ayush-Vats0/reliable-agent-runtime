#ifndef RUNTIME_POLICY_OUTCOME_HPP
#define RUNTIME_POLICY_OUTCOME_HPP

namespace runtime
{

enum class PolicyOutcome
{
    PASS,
    REJECT,
    HOLD,
    ERROR
};

} // namespace runtime

#endif // RUNTIME_POLICY_OUTCOME_HPP

