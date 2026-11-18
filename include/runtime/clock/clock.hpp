#ifndef CLOCK_HPP
#define CLOCK_HPP

#include "runtime/common/time_point.hpp"

namespace runtime
{

class IClock
{
public:

    virtual ~IClock() = default;

    virtual TimePoint now() const = 0;

};

}

#endif

/*
Abstract interface: cannot instantiate IClock directly.



now() is const: reading time must not change the clock interface's observable state.



Virtual destructor: safe destruction through a base-class pointer if ever required.



Registry receives a non-owning IClock&.
*/
