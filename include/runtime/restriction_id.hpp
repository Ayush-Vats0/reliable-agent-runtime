#ifndef RESTRICTION_ID_HPP
#define RESTRICTION_ID_HPP

#include <string>
#include <stdexcept>

namespace runtime
{

struct RestrictionId
{
private:
    std::string value;

public:
    explicit RestrictionId(const std::string& id) : value(id) //using explicit to prevent implicit string conversion
    {
        if (value.empty())
        {
            throw std::invalid_argument("RestrictionId cannot be empty");
        }
    }

    const std::string& getValue() const
    {
        return value;
    }

    //To prevent reassignment by making identifiers immutable after construction
    RestrictionId& operator=(const RestrictionId&) = delete;

    RestrictionId& operator=(RestrictionId&&) = delete;

    //defined equality operator to compare two operation ids
    bool operator==(const OperationId& other) const
    {
         return value == other.value;
    }

    bool operator!=(const OperationId& other) const
    {
         return value != other.value;
    }
};

}

#endif
