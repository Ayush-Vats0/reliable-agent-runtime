#pragma once

namespace runtime::execution
{

class ExecutionEvidence
{
public:
    virtual ~ExecutionEvidence() = default;

protected:
    ExecutionEvidence() = default;
};

} // namespace runtime::execution

