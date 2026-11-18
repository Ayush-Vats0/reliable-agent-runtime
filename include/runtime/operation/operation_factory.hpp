#ifndef OPERATION_FACTORY_HPP
#define OPERATION_FACTORY_HPP

#include <memory>
#include "operation_id.hpp"

namespace runtime
{

class Operation;
class RuntimeController;

class OperationFactory
{
private:
    friend class RuntimeController;

    static std::unique_ptr<Operation> create(
        const OperationId& operation_id
    );
};

}

#endif
