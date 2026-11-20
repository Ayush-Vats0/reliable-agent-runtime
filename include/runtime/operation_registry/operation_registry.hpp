#ifndef OPERATION_REGISTRY_HPP
#define OPERATION_REGISTRY_HPP

#include <cstddef>
#include <memory>
#include <optional>
#include <vector>

#include "runtime/operation/operation.hpp"
#include "runtime/operation_registry/operation_registration_result.hpp"

namespace runtime
{

class OperationRegistry
{
public:

    // Default construction creates an empty Registry.
    OperationRegistry() = default;

    // Copy and move operations are prohibited.
    OperationRegistry(const OperationRegistry&) = delete;
    OperationRegistry& operator=(const OperationRegistry&) = delete;

    OperationRegistry(OperationRegistry&&) = delete;
    OperationRegistry& operator=(OperationRegistry&&) = delete;

    // Register a new Operation and transfer ownership on success.
    OperationRegistrationResult registerOperation(std::unique_ptr<Operation>& operation);

    // Find a registered Operation.
    Operation* findOperation(const OperationId& operation_id);

    // Const lookup.
    const Operation* findOperation(const OperationId& operation_id) const;

    // Retrieve a detached snapshot.
    std::optional<OperationSnapshot> getOperationSnapshot(const OperationId& operation_id) const;

    // Read-only Registry inspection.
    std::size_t size() const noexcept;

    bool empty() const noexcept;

private:

    // Exclusive ownership of registered Operations.
    std::vector<std::unique_ptr<Operation>> operations;
};

}

#endif
