#ifndef RESTRICTION_STATUS_HPP
#define RESTRICTION_STATUS_HPP

namespace runtime
{

enum class RestrictionStatus
{
    ACTIVE,
    RELEASED,
    EXPIRED
};

}

#endif

/*
ACTIVE → RELEASED



ACTIVE → EXPIRED
*/
