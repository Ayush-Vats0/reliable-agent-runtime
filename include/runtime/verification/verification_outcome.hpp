#pragma once

namespace runtime::verification
{

enum class VerificationOutcome
{
    MATCH,
    MISMATCH,
    UNABLE_TO_VERIFY,
    NOT_APPLICABLE,
    ERROR
};

} // namespace runtime::verification
