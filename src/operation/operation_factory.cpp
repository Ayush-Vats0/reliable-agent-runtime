#include "runtime/operation/operation_factory.hpp"
#include "runtime/operation/operation.hpp"

namespace runtime
{

std::unique_ptr<Operation> OperationFactory::create(
    const OperationId& operation_id
)
{
    return std::unique_ptr<Operation>(
        new Operation(operation_id)
    );
}

}
