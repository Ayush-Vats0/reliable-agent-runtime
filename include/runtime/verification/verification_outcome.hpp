#pragma once

namespace runtime::verification
{

enum class VerificationOutcome
{
    SATISFIED,
    MISMATCH,
    PENDING,
    ERROR
};

} // namespace runtime::verification
