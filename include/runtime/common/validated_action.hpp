#pragma once

namespace runtime::common {

class ValidatedAction {
public:
    virtual ~ValidatedAction() = 0;
};

inline ValidatedAction::~ValidatedAction() = default;

} // namespace runtime::common

