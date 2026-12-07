#include "runtime/recovery/reconciliation_configuration_validator.hpp"

namespace runtime::recovery
{

ReconciliationConfigurationValidationResult ReconciliationConfigurationValidator::validate(const ReconciliationConfiguration& configuration
)
{
    ReconciliationConfigurationValidationResult result;

    if (configuration.maximumQueries() == 0)
    {
        result.issues.push_back({
            ReconciliationConfigurationErrorCode::MAXIMUM_QUERIES_MUST_BE_POSITIVE,
            "Maximum reconciliation queries must be greater than zero."
        });
    }

    if (configuration.maximumProcessingDuration().count() <= 0)
    {
        result.issues.push_back({
            ReconciliationConfigurationErrorCode::MAXIMUM_PROCESSING_DURATION_MUST_BE_POSITIVE,
            "Maximum processing duration must be greater than zero."
        });
    }

    result.status = result.issues.empty()
        ? ReconciliationConfigurationValidationStatus::VALID
        : ReconciliationConfigurationValidationStatus::INVALID;

    return result;
}

}
