#ifndef RESTRICTION_TYPE_HPP
#define RESTRICTION_TYPE_HPP

namespace runtime
{

enum class RestrictionType
{
    UNRESOLVED_OPERATION,
    EXECUTOR_HEALTH,
    COOLDOWN,
    OTHER_POLICY,
    RUNTIME_COORDINATION
};

}

#endif
