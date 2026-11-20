#include "runtime/operation_registry/operation_registry.hpp"

#include <stdexcept>
#include <utility>

namespace runtime
{

OperationRegistrationResult OperationRegistry::registerOperation(std::unique_ptr<Operation>& operation)
{
    // Step 1: Reject a null ownership handle.
    if (!operation)
    {
        return OperationRegistrationResult::NULL_OPERATION;
    }

    // Step 2: Obtain the incoming Operation identity.
    const OperationId& operation_id = operation->getOperationId();

    // Step 3: Reject duplicate Operation identity.
    if (findOperation(operation_id) != nullptr)
    {
        return OperationRegistrationResult::DUPLICATE_OPERATION_ID;
    }

    // Step 4: Check container capacity.
    if (operations.size() == operations.max_size())
    {
        throw std::length_error("OperationRegistry has reached its maximum capacity");
    }

    // Step 5: Prepare storage before ownership transfer.
    operations.reserve(operations.size() + 1);

    // Step 6: Transfer ownership to the Registry.
    operations.push_back(std::move(operation));

    // Step 7: Report successful registration.
    return OperationRegistrationResult::REGISTERED;
}


Operation* OperationRegistry::findOperation(const OperationId& operation_id)
{
    for (const auto& operation : operations)
    {
        if (operation->getOperationId() == operation_id)
        {
            return operation.get();
        }
    }

    return nullptr;
}


const Operation* OperationRegistry::findOperation(const OperationId& operation_id) const
{
    for (const auto& operation : operations)
    {
        if (operation->getOperationId() == operation_id)
        {
            return operation.get();
        }
    }

    return nullptr;
}


std::optional<OperationSnapshot>
OperationRegistry::getOperationSnapshot(const OperationId& operation_id) const
{
    const Operation* operation = findOperation(operation_id);

    if (operation == nullptr)
    {
        return std::nullopt;
    }

    return operation->createSnapshot();
}


std::size_t OperationRegistry::size() const noexcept
{
    return operations.size();
}


bool OperationRegistry::empty() const noexcept
{
    return operations.empty();
}

}
