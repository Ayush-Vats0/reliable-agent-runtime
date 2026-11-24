#pragma once

namespace runtime::common {

class ValidatedExpectedOutcome {
public:
    virtual ~ValidatedExpectedOutcome() = 0;
};

inline ValidatedExpectedOutcome::~ValidatedExpectedOutcome() = default;

} // namespace runtime::common

