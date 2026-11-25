#include "runtime/operation/operation_factory.hpp"
#include "runtime/operation/operation.hpp"

namespace runtime
{

std::unique_ptr<Operation> OperationFactory::create(const OperationId& operation_id, std::shared_ptr<const runtime::common::ValidatedAction> validated_action,
std::shared_ptr<const runtime::common::ValidatedExpectedOutcome> validated_expected_outcome)
{
    return std::unique_ptr<Operation>(new Operation(operation_id, std::move(validated_action), std::move(validated_expected_outcome)));
}

}
