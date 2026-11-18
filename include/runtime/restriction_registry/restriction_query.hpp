#ifndef RESTRICTION_QUERY_HPP
#define RESTRICTION_QUERY_HPP

#include <optional>

#include "runtime/restriction_registry/restriction_type.hpp"
#include "runtime/restriction_registry/restriction_status.hpp"

namespace runtime
{

struct RestrictionQuery
{
    std::optional<RestrictionType> restriction_type;
    std::optional<RestrictionStatus> status;
};

}

#endif

/*
The two filters use AND semantics.
Type filter   Status filter	          Behaviour
Absent	        Absent	                Return all records
Present	        Absent	                Match type
Absent	        Present	                Match status
Present	        Present	                Match both

This query object does not trigger expiration processing. It is purely an inspection criterion.
*/
