#ifndef RUNTIME_POLICY_RESULT_HPP
#define RUNTIME_POLICY_RESULT_HPP

#include <optional>
#include <string>
#include <vector>

#include "runtime/admission_control/policy_outcome.hpp"

namespace runtime
{

struct PolicyResult
{
    std::string policy_id;

    std::vector<std::string> reason_codes;

    std::optional<std::string> error_message;

    PolicyOutcome outcome{PolicyOutcome::ERROR};
};

} // namespace runtime

#endif // RUNTIME_POLICY_RESULT_HPP

