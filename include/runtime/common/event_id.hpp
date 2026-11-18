#ifndef EVENT_ID_HPP
#define EVENT_ID_HPP

#include <string>
#include <stdexcept>

namespace runtime
{

struct EventId
{
private:
    std::string value;

public:
    explicit EventId(const std::string& id) : value(id) //using explicit to prevent implicit string conversion
    {
        if (value.empty())
        {
            throw std::invalid_argument("EventId cannot be empty");
        }
    }

    const std::string& getValue() const
    {
        return value;
    }

    // Copy construction is allowed
    EventId(const EventId&) = default;

    //To prevent reassignment by making identifiers immutable after construction
    EventId& operator=(const EventId&) = delete;

    EventId& operator=(EventId&&) = delete;

    //defined equality operator to compare two event ids
    bool operator==(const EventId& other) const
    {
         return value == other.value;
    }

    bool operator!=(const EventId& other) const
    {
         return value != other.value;
    }

    EventId(EventId&& other) noexcept = default; //vector reallocation to move existing attempts without throwing

};

}

#endif
