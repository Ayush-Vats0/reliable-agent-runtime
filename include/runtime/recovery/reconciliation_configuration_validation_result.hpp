#ifndef RUNTIME_RECONCILIATION_CONFIGURATION_VALIDATION_RESULT_HPP
#define RUNTIME_RECONCILIATION_CONFIGURATION_VALIDATION_RESULT_HPP

#include <string>
#include <vector>

namespace runtime::recovery
{

enum class ReconciliationConfigurationValidationStatus
{
    VALID,
    INVALID
};

enum class ReconciliationConfigurationErrorCode
{
    MAXIMUM_QUERIES_MUST_BE_POSITIVE,
    MAXIMUM_PROCESSING_DURATION_MUST_BE_POSITIVE
};

struct ReconciliationConfigurationIssue
{
    ReconciliationConfigurationErrorCode error_code;

    std::string message;
};

struct ReconciliationConfigurationValidationResult
{
    ReconciliationConfigurationValidationStatus status{ReconciliationConfigurationValidationStatus::INVALID};

    std::vector<ReconciliationConfigurationIssue> issues{};
};

}

#endif
