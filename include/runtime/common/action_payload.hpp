#pragma once

namespace runtime
{

class ActionPayload
{
public:
    virtual ~ActionPayload() = 0;
};

inline ActionPayload::~ActionPayload() = default;

} // namespace runtime

