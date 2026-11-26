#ifndef OPERATION_FACTORY_HPP
#define OPERATION_FACTORY_HPP

#include <memory>

#include "runtime/common/validated_action.hpp"
#include "runtime/common/validated_expected_outcome.hpp"
#include "operation_id.hpp"
#include "runtime/common/action_intent.hpp"

namespace runtime
{

class Operation;
class RuntimeController;

class OperationFactory
{
private:
    friend class RuntimeController;

    static std::unique_ptr<Operation> create(const OperationId& operation_id, const ActionIntent& original_action_intent,
    std::shared_ptr<const runtime::common::ValidatedAction> validated_action,
    std::shared_ptr<const runtime::common::ValidatedExpectedOutcome> validated_expected_outcome);
};

}

#endif
