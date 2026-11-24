#pragma once

namespace runtime
{

class ExpectedOutcome
{
public:
    virtual ~ExpectedOutcome() = 0;
};

inline ExpectedOutcome::~ExpectedOutcome() = default;

} // namespace runtime

