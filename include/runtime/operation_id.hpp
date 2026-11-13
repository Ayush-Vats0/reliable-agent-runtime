#ifndef OPERATION_ID_HPP
#define OPERATION_ID_HPP

#include <string>
#include <stdexcept>

namespace runtime
{

struct OperationId
{
private:
    std::string value;

public:
    explicit OperationId(const std::string& id) : value(id) //using explicit to prevent implicit string conversion
    {
        if (value.empty())
        {
            throw std::invalid_argument("OperationId cannot be empty");
        }
    }

    const std::string& getValue() const
    {
        return value;
    }

    // Copy construction is allowed
    OperationId(const OperationId&) = default;

    //To prevent reassignment by making identifiers immutable after construction
    OperationId& operator=(const OperationId&) = delete;

    OperationId& operator=(OperationId&&) = delete;

    //defined equality operator to compare two operation ids
    bool operator==(const OperationId& other) const
    {
         return value == other.value;
    }

    bool operator!=(const OperationId& other) const
    {
         return value != other.value;
    }

    OperationId(OperationId&& other) noexcept = default; //vector reallocation to move existing attempts without throwing

};

}

#endif
