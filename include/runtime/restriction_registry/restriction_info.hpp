#ifndef RESTRICTION_INFO_HPP
#define RESTRICTION_INFO_HPP

#include <string>

#include "runtime/restriction_registry/restriction_id.hpp"
#include "runtime/restriction_registry/restriction_type.hpp"

namespace runtime
{

struct RestrictionInfo
{
    RestrictionId restriction_id;
    RestrictionType type;
    bool blocks_execution;
    std::string blocking_reason;
};

}

#endif

/*
This is deliberately different from RestrictionSnapshot.

A snapshot describes a stored record. RestrictionInfo describes a restriction's participation in the current assessment.
*/
