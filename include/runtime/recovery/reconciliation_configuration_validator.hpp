#ifndef RUNTIME_RECONCILIATION_CONFIGURATION_VALIDATOR_HPP
#define RUNTIME_RECONCILIATION_CONFIGURATION_VALIDATOR_HPP

#include "runtime/recovery/reconciliation_configuration.hpp"

#include "runtime/recovery/reconciliation_configuration_validation_result.hpp"

namespace runtime::recovery
{

class ReconciliationConfigurationValidator final
{
public:

    [[nodiscard]]
    static ReconciliationConfigurationValidationResult validate(const ReconciliationConfiguration& configuration);
};

}

#endif
