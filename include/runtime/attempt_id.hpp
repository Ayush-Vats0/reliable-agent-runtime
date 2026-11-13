#ifndef ATTEMPT_ID_HPP
#define ATTEMPT_ID_HPP

#include <string>
#include <stdexcept>

namespace runtime
{

struct AttemptId
{
private:
    std::string value;

public:
    explicit AttemptId(const std::string& id) : value(id) //using explicit to prevent implicit string conversion
    {
        if (value.empty())
        {
            throw std::invalid_argument("AttemptId cannot be empty");
        }
    }

    const std::string& getValue() const
    {
        return value;
    }

    //Copy construction is allowed
    AttemptId(const AttemptId&) = default;

    //To prevent reassignment by making identifiers immutable after construction
    AttemptId& operator=(const AttemptId&) = delete;

    AttemptId& operator=(AttemptId&&) = delete;

    //defined equality operator to compare two attempt ids
    bool operator==(const AttemptId& other) const
    {
         return value == other.value;
    }

    bool operator!=(const AttemptId& other) const
    {
         return value != other.value;
    }

    AttemptId(AttemptId&& other) noexcept = default; //vector reallocation to move existing attempts without throwing

};

}

#endif
