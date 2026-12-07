#ifndef RETRY_SAFETY_HPP
#define RETRY_SAFETY_HPP

namespace runtime::recovery
{

enum class RetrySafety
{
    NOT_ESTABLISHED = 0,
    SAFE = 1,
    UNSAFE = 2
};

}

#endif
