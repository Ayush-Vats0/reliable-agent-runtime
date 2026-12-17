#include "warehouse_command_handler.hpp"
#include <charconv>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>
#include "runtime/common/action_intent.hpp"
#include "runtime/simulated_environment/warehouse_action_payloads.hpp"
#include "runtime/simulated_environment/warehouse_expected_outcomes.hpp"
#include "runtime/operation/lifecycle_state.hpp"
#include "runtime/operation/execution_status.hpp"
#include "runtime/verification/verification_outcome.hpp"
#include "runtime/event_logger/event_log_viewer_session.hpp"
#include "runtime/operation/operation_failure_kind.hpp"
#include "runtime/execution/execution_result.hpp"
#include "runtime/execution/execution_outcome.hpp"
#include "runtime/execution/execution_effect_disposition.hpp"
#include "runtime/recovery/reconciliation_result.hpp"
#include <stdexcept>
#include <memory>
#include <utility>

namespace app::cli
{

namespace
{

std::vector<std::string> tokenize(const std::string& command_line)
{
    std::istringstream stream(command_line);
    std::vector<std::string> tokens;

    std::string token;

    while (stream >> token)
    {
        tokens.push_back(std::move(token));
    }

    return tokens;
}

bool parseUnsignedInteger(const std::string& text, std::uint64_t& value
)
{
    if (text.empty())
    {
        return false;
    }

    std::uint64_t parsed_value{0};

    const char* first = text.data();
    const char* last = first + text.size();

    const auto result = std::from_chars(
        first,
        last,
        parsed_value
    );

    if (result.ec != std::errc{} || result.ptr != last)
    {
        return false;
    }

    value = parsed_value;
    return true;
}

void printHelp(std::ostream& output)
{
    output
        << "\nAvailable commands:\n\n"
        << "  1. help --> "
        << "  Display this help information.\n\n"
        << "  2. inventory <sku> <location> --> "
        << "  Inspect current inventory without creating an operation.\n\n"
        << "  3. inspect <sku> <location> <expected-qty> --> "
        << "  Submit an inventory inspection action.\n\n"
        << "  4. receive <sku> <location> <quantity> <expected-qty> --> "
        << "  Submit a stock-receiving action.\n\n"
        << "  5. pick <sku> <location> <quantity> <expected-qty> --> "
        << "  Submit a stock-picking action.\n\n"
        << "  6. transfer <sku> <source> <destination> <quantity> <expected-source-qty> <expected-destination-qty> --> "
        << "  Submit a stock-transfer action.\n\n"
        << "  7. advance --> "
        << "  Advance pending runtime processing once.\n\n"
        << "  8. status <operation-id> --> "
        << "  Inspect an operation's current state.\n\n"
        << "  9. events --> "
        << "  Open the Event Log Viewer.\n\n"
        << "  10. quit --> "
        << "  Exit the application.\n\n";
}

void printUsageError(const std::string& command, const std::string& expected_syntax, std::ostream& output)
{
    output
        << "Invalid arguments for command '"
        << command
        << "'.\n"
        << "Expected: "
        << expected_syntax
        << "\n";
}


const char* actionProcessingStatusName(runtime::ActionProcessingStatus status)
{
    using Status = runtime::ActionProcessingStatus;

    switch (status)
    {
        case Status::REQUEST_REJECTED:
            return "REQUEST_REJECTED";

        case Status::VALIDATION_ERROR:
            return "VALIDATION_ERROR";

        case Status::RESTRICTION_BLOCKED:
            return "RESTRICTION_BLOCKED";

        case Status::RESTRICTION_ASSESSMENT_ERROR:
            return "RESTRICTION_ASSESSMENT_ERROR";

        case Status::ADMISSION_REJECTED:
            return "ADMISSION_REJECTED";

        case Status::ADMISSION_ERROR:
            return "ADMISSION_ERROR";

        case Status::ADMISSION_HOLD:
            return "ADMISSION_HOLD";

        case Status::PRECONDITION_FAILED:
            return "PRECONDITION_FAILED";

        case Status::PRECONDITION_ERROR:
            return "PRECONDITION_ERROR";

        case Status::OPERATION_CREATION_ERROR:
            return "OPERATION_CREATION_ERROR";

        case Status::OPERATION_REGISTRATION_ERROR:
            return "OPERATION_REGISTRATION_ERROR";

        case Status::OPERATION_COORDINATION_ERROR:
            return "OPERATION_COORDINATION_ERROR";

        case Status::PRE_EXECUTION_EVENT_PENDING:
            return "PRE_EXECUTION_EVENT_PENDING";

        case Status::OPERATION_ACCEPTED:
            return "OPERATION_ACCEPTED";
    }

    return "UNKNOWN_STATUS";
}

const char* executionOutcomeName(runtime::execution::ExecutionOutcome outcome)
{
    using Outcome = runtime::execution::ExecutionOutcome;

    switch (outcome)
    {
        case Outcome::CONFIRMED_SUCCESS:
            return "CONFIRMED_SUCCESS";

        case Outcome::CONFIRMED_FAILURE:
            return "CONFIRMED_FAILURE";

        case Outcome::PENDING:
            return "PENDING";

        case Outcome::UNKNOWN:
            return "UNKNOWN";
    }

    return "UNKNOWN_EXECUTION_OUTCOME";
}

const char* executionEffectDispositionName(runtime::execution::ExecutionEffectDisposition disposition
)
{
    using Disposition = runtime::execution::ExecutionEffectDisposition;

    switch (disposition)
    {
        case Disposition::NO_EFFECT_CONFIRMED:
            return "NO_EFFECT_CONFIRMED";

        case Disposition::EFFECT_CONFIRMED:
            return "EFFECT_CONFIRMED";

        case Disposition::EFFECT_UNKNOWN:
            return "EFFECT_UNKNOWN";
    }

    return "UNKNOWN_EFFECT_DISPOSITION";
}


void printExecutionResults(const std::vector<runtime::execution::ExecutionResult>& results, std::ostream& output)
{
    if (results.empty())
    {
        return;
    }

    output << "\nExecution Details\n";
    output << "-----------------\n";

    for (const auto& result : results)
    {
        output
            << "Operation ID       : "
            << result.operationId().getValue()
            << '\n'
            << "Attempt ID         : "
            << result.attemptId().getValue()
            << '\n'
            << "Execution outcome  : "
            << executionOutcomeName(result.outcome())
            << '\n'
            << "Effect disposition : "
            << executionEffectDispositionName(
                result.effectDisposition()
            )
            << "\n\n";
    }
}

const char* verificationOutcomeName(runtime::verification::VerificationOutcome outcome);

const char* reconciliationDispositionName(runtime::recovery::ReconciliationDisposition disposition)
{
    using Disposition = runtime::recovery::ReconciliationDisposition;

    switch (disposition)
    {
        case Disposition::CONFIRMED_SUCCESS:
            return "CONFIRMED_SUCCESS";

        case Disposition::CONFIRMED_FAILURE:
            return "CONFIRMED_FAILURE";

        case Disposition::PENDING:
            return "PENDING";

        case Disposition::UNKNOWN:
            return "UNKNOWN";

        case Disposition::NO_RECORDED_RESULT:
            return "NO_RECORDED_RESULT";

        case Disposition::QUERY_ERROR:
            return "QUERY_ERROR";

        case Disposition::QUERY_LIMIT_EXHAUSTED:
            return "QUERY_LIMIT_EXHAUSTED";

        case Disposition::PROCESSING_DURATION_EXHAUSTED:
            return "PROCESSING_DURATION_EXHAUSTED";

        case Disposition::INVALID_RESULT_IDENTITY:
            return "INVALID_RESULT_IDENTITY";

        case Disposition::INVALID_CONTEXT:
            return "INVALID_CONTEXT";

        case Disposition::INVALID_EXECUTION_RESULT:
            return "INVALID_EXECUTION_RESULT";

        case Disposition::CONFIGURATION_ERROR:
            return "CONFIGURATION_ERROR";
    }

    return "UNKNOWN_RECONCILIATION_DISPOSITION";
}

void printVerificationResults(
    const std::vector<runtime::verification::VerificationResult>& results,
    std::ostream& output)
{
    if (results.empty())
    {
        return;
    }

    output << "\nVerification Details\n";
    output << "--------------------\n";

    for (const auto& result : results)
    {
        output
            << "Operation ID        : "
            << result.operationId().getValue()
            << '\n'
            << "Attempt ID          : "
            << result.attemptId().getValue()
            << '\n'
            << "Verification outcome: "
            << verificationOutcomeName(result.outcome())
            << "\n\n";
    }
}

void printReconciliationResults(const std::vector<runtime::ReconciliationAttemptResult>& results, std::ostream& output)
{
    if (results.empty())
    {
        return;
    }

    output << "\nReconciliation Details\n";
    output << "----------------------\n";

    for (const auto& result : results)
    {
        const auto& reconciliation = result.reconciliation_result;

        output
            << "Operation ID         : "
            << result.operation_id.getValue()
            << '\n'
            << "Attempt ID           : "
            << result.attempt_id.getValue()
            << '\n'
            << "Disposition          : "
            << reconciliationDispositionName(
                reconciliation.disposition()
            )
            << '\n'
            << "Query performed      : "
            << (reconciliation.queryPerformed() ? "YES" : "NO")
            << '\n';

        const auto& execution_result = reconciliation.executionResult();

        if (execution_result.has_value())
        {
            output
                << "Returned execution outcome : "
                << executionOutcomeName(execution_result->outcome())
                << '\n'
                << "Returned effect disposition: "
                << executionEffectDispositionName(
                    execution_result->effectDisposition()
                )
                << '\n';
        }
        else
        {
            output << "Returned execution result : NONE\n";
        }

        output << '\n';
    }
}

void submitActionIntent(
    runtime::RuntimeController& runtime_controller,
    const runtime::ActionIntent& intent,
    std::ostream& output)
{
    const runtime::ActionProcessingResult result = runtime_controller.processAction(intent);

    output
        << "\nRuntime submission result: "
        << actionProcessingStatusName(result.status)
        << '\n';

    if (result.operation_id.has_value())
    {
        output
            << "Operation ID: "
            << result.operation_id->getValue()
            << '\n';
    }

    for (const std::string& reason : result.reason_codes)
    {
        output << "Reason: " << reason << '\n';
    }

    if (
        result.status != runtime::ActionProcessingStatus::OPERATION_ACCEPTED &&
        result.status != runtime::ActionProcessingStatus::PRE_EXECUTION_EVENT_PENDING
    )
    {
        return;
    }

    // Advance the runtime once. Further progress remains explicit
    // through the CLI's future "advance" command.
    const runtime::AdvancePendingOperationsResult advancement = runtime_controller.advancePendingOperations();

    output << "\nOne runtime advancement completed.\n";

    output
        << "Execution results : "
        << advancement.execution_results.size()
        << '\n'
        << "Verification results : "
        << advancement.verification_results.size()
        << '\n'
        << "Reconciliation results : "
        << advancement.reconciliation_results.size()
        << '\n';

    printExecutionResults(advancement.execution_results, output);

    printVerificationResults(advancement.verification_results, output);

    printReconciliationResults(advancement.reconciliation_results, output);

    if (advancement.coordination_failure.has_value())
    {
        output
            << "Coordination failure: "
            << advancement.coordination_failure->detail
            << '\n';
    }

    output << '\n';
}

const char* lifecycleStateName(runtime::LifecycleState state)
{
    using State = runtime::LifecycleState;

    switch (state)
    {
        case State::IDLE: return "IDLE";
        case State::VALIDATING: return "VALIDATING";
        case State::READY: return "READY";
        case State::EXECUTING: return "EXECUTING";
        case State::VERIFYING: return "VERIFYING";
        case State::RECONCILING: return "RECONCILING";
        case State::RECOVERING: return "RECOVERING";
        case State::COMPLETED: return "COMPLETED";
        case State::FAILED: return "FAILED";
        case State::UNRESOLVED: return "UNRESOLVED";
    }

    return "UNKNOWN";
}

const char* operationFailureKindName(runtime::OperationFailureKind kind)
{
    using Kind = runtime::OperationFailureKind;

    switch (kind)
    {
        case Kind::FINAL_CONSISTENCY_VALIDATION_FAILURE:
            return "FINAL_CONSISTENCY_VALIDATION_FAILURE";

        case Kind::PRE_EXECUTION_EVENT_APPEND_FAILURE:
            return "PRE_EXECUTION_EVENT_APPEND_FAILURE";

        case Kind::PRE_EXECUTION_COORDINATION_FAILURE:
            return "PRE_EXECUTION_COORDINATION_FAILURE";

        case Kind::RECOVERY_NOT_PERMITTED:
            return "RECOVERY_NOT_PERMITTED";
    }

    return "UNKNOWN_FAILURE_KIND";
}

const char* executionStatusName(runtime::ExecutionStatus status)
{
    using Status = runtime::ExecutionStatus;

    switch (status)
    {
        case Status::NOT_STARTED: return "NOT_STARTED";
        case Status::PENDING: return "PENDING";
        case Status::SUCCEEDED: return "SUCCEEDED";
        case Status::FAILED: return "FAILED";
        case Status::UNKNOWN: return "UNKNOWN";
    }

    return "UNKNOWN";
}

const char* verificationOutcomeName(
    runtime::verification::VerificationOutcome outcome
)
{
    using Outcome = runtime::verification::VerificationOutcome;

    switch (outcome)
    {
        case Outcome::MATCH: return "MATCH";
        case Outcome::MISMATCH: return "MISMATCH";
        case Outcome::UNABLE_TO_VERIFY: return "UNABLE_TO_VERIFY";
        case Outcome::NOT_APPLICABLE: return "NOT_APPLICABLE";
        case Outcome::ERROR: return "ERROR";
    }

    return "UNKNOWN";
}

const char* barrierStateName(runtime::PreExecutionBarrierState state)
{
    using State = runtime::PreExecutionBarrierState;

    switch (state)
    {
        case State::SUBMISSION_REQUIRED: return "SUBMISSION_REQUIRED";
        case State::APPEND_PENDING: return "APPEND_PENDING";
        case State::APPEND_CONFIRMED: return "APPEND_CONFIRMED";
        case State::TERMINAL_FAILURE: return "TERMINAL_FAILURE";
        case State::LOGGER_STATE_ERROR: return "LOGGER_STATE_ERROR";
    }

    return "UNKNOWN";
}

} // namespace


WarehouseCommandHandler::WarehouseCommandHandler(
    runtime::RuntimeController& runtime_controller,
    const runtime::warehouse::WarehouseSimulator& warehouse_simulator,
    runtime::IEventHistoryReader& event_history_reader
) noexcept
    : runtime_controller_(runtime_controller),
      warehouse_simulator_(warehouse_simulator),
      event_history_reader_(event_history_reader)
{
}


bool WarehouseCommandHandler::handleCommand(
    const std::string& command_line,
    std::istream& input,
    std::ostream& output
)
{
    const std::vector<std::string> tokens = tokenize(command_line);

    if (tokens.empty())
    {
        return true;
    }

    const std::string& command = tokens[0];

    // ------------------------------------------------------------
    // HELP
    // ------------------------------------------------------------

    if (command == "help")
    {
        if (tokens.size() != 1)
        {
            printUsageError("help", "help", output);
            return true;
        }

        printHelp(output);
        return true;
    }

    // ------------------------------------------------------------
    // QUIT
    // ------------------------------------------------------------

    if (command == "quit")
    {
        if (tokens.size() != 1)
        {
            printUsageError("quit", "quit", output);
            return true;
        }

        return false;
    }

    // ------------------------------------------------------------
    // INVENTORY
    // ------------------------------------------------------------

    if (command == "inventory")
    {
        if (tokens.size() != 3)
        {
            printUsageError(
                "inventory",
                "inventory <sku> <location>",
                output
            );

            return true;
        }

        const std::string& sku_id = tokens[1];
        const std::string& location_id = tokens[2];

        if (!warehouse_simulator_.hasSku(sku_id))
        {
            output << "Unknown SKU: " << sku_id << '\n';
            return true;
        }

        if (!warehouse_simulator_.hasLocation(location_id))
        {
            output << "Unknown location: " << location_id << '\n';
            return true;
        }

        const auto quantity =
            warehouse_simulator_.inventoryQuantity(
                sku_id,
                location_id
            );

        if (!quantity.has_value())
        {
            output
                << "Inventory information is unavailable for "
                << sku_id
                << " at "
                << location_id
                << ".\n";

            return true;
        }

        output
            << "\nWarehouse Inventory\n"
            << "-------------------\n"
            << "SKU       : " << sku_id << '\n'
            << "Location  : " << location_id << '\n'
            << "Quantity  : " << *quantity << '\n';

        const auto occupancy = warehouse_simulator_.locationOccupancy(location_id);

        const auto capacity = warehouse_simulator_.locationCapacity(location_id);

        if (occupancy.has_value() && capacity.has_value())
        {
            output
                << "Occupancy : " << *occupancy << '\n'
                << "Capacity  : " << *capacity << '\n';
        }

        output << '\n';

        return true;
    }

    // ------------------------------------------------------------
    // ACTION COMMANDS
    // ------------------------------------------------------------
    // ------------------------------------------------------------
    // INSPECT
    // ------------------------------------------------------------

    if (command == "inspect")
    {
        if (tokens.size() != 4)
        {
            printUsageError(
                "inspect",
                "inspect <sku> <location> <expected-qty>",
                output
            );

            return true;
        }

        std::uint64_t expected_quantity{0};

        if (!parseUnsignedInteger(tokens[3], expected_quantity))
        {
            output << "Invalid expected quantity.\n";
            return true;
        }

        runtime::ActionIntent intent{
            std::make_shared<runtime::warehouse::InspectInventoryAction>(
                tokens[1],
                tokens[2]
            ),
            std::make_shared<runtime::warehouse::InventoryQuantityExpectedOutcome>(
                tokens[1],
                tokens[2],
                expected_quantity
            )
        };

        submitActionIntent(runtime_controller_, intent, output);
        return true;
    }

    // ------------------------------------------------------------
    // RECEIVE
    // ------------------------------------------------------------

    if (command == "receive")
    {
        if (tokens.size() != 5)
        {
            printUsageError(
                "receive",
                "receive <sku> <location> <quantity> <expected-qty>",
                output
            );

            return true;
        }

        std::uint64_t quantity{0};
        std::uint64_t expected_quantity{0};

        if (
            !parseUnsignedInteger(tokens[3], quantity) ||
            !parseUnsignedInteger(tokens[4], expected_quantity)
        )
        {
            output << "Invalid numeric argument.\n";
            return true;
        }

        runtime::ActionIntent intent{
            std::make_shared<runtime::warehouse::ReceiveStockAction>(
                tokens[1],
                tokens[2],
                quantity
            ),
            std::make_shared<runtime::warehouse::InventoryQuantityExpectedOutcome>(
                tokens[1],
                tokens[2],
                expected_quantity
            )
        };

        submitActionIntent(runtime_controller_, intent, output);
        return true;
    }

    // ------------------------------------------------------------
    // PICK
    // ------------------------------------------------------------

    if (command == "pick")
    {
        if (tokens.size() != 5)
        {
            printUsageError(
                "pick",
                "pick <sku> <location> <quantity> <expected-qty>",
                output
            );

            return true;
        }

        std::uint64_t quantity{0};
        std::uint64_t expected_quantity{0};

        if (
            !parseUnsignedInteger(tokens[3], quantity) ||
            !parseUnsignedInteger(tokens[4], expected_quantity)
        )
        {
            output << "Invalid numeric argument.\n";
            return true;
        }

        runtime::ActionIntent intent{
            std::make_shared<runtime::warehouse::PickStockAction>(
                tokens[1],
                tokens[2],
                quantity
            ),
            std::make_shared<runtime::warehouse::InventoryQuantityExpectedOutcome>(
                tokens[1],
                tokens[2],
                expected_quantity
            )
        };

        submitActionIntent(runtime_controller_, intent, output);
        return true;
    }

    // ------------------------------------------------------------
    // TRANSFER
    // ------------------------------------------------------------

    if (command == "transfer")
    {
        if (tokens.size() != 7)
        {
            printUsageError(
                "transfer",
                "transfer <sku> <source> <destination> <quantity> "
                "<expected-source-qty> <expected-destination-qty>",
                output
            );

            return true;
        }

        std::uint64_t quantity{0};
        std::uint64_t expected_source_quantity{0};
        std::uint64_t expected_destination_quantity{0};

        if (
            !parseUnsignedInteger(tokens[4], quantity) ||
            !parseUnsignedInteger(tokens[5], expected_source_quantity) ||
            !parseUnsignedInteger(tokens[6], expected_destination_quantity)
        )
        {
            output << "Invalid numeric argument.\n";
            return true;
        }

        runtime::ActionIntent intent{
            std::make_shared<runtime::warehouse::TransferStockAction>(
                tokens[1],
                tokens[2],
                tokens[3],
                quantity
            ),
            std::make_shared<runtime::warehouse::TransferExpectedOutcome>(
                tokens[1],
                tokens[2],
                expected_source_quantity,
                tokens[3],
                expected_destination_quantity
            )
        };

        submitActionIntent(runtime_controller_, intent, output);
        return true;
    }


    // ------------------------------------------------------------
    // REMAINING COMMANDS
    // ------------------------------------------------------------
    // ------------------------------------------------------------
    // ADVANCE
    // ------------------------------------------------------------

    if (command == "advance")
    {
        if (tokens.size() != 1)
        {
            printUsageError("advance", "advance", output);
            return true;
        }

        const runtime::AdvancePendingOperationsResult result = runtime_controller_.advancePendingOperations();

        output << "\nRuntime Advancement Report\n";
        output << "---------------------------\n";

        output
            << "Pre-execution submissions : "
            << result.submission_results.size() << '\n'
            << "Execution results         : "
            << result.execution_results.size() << '\n'
            << "Verification results      : "
            << result.verification_results.size() << '\n'
            << "Reconciliation results    : "
            << result.reconciliation_results.size() << '\n';

        printExecutionResults(result.execution_results, output);

        printVerificationResults(result.verification_results, output);

        printReconciliationResults(result.reconciliation_results, output);

        if (result.reconciliation_result.has_value())
        {
            output << "Event reconciliation      : completed\n";
        }

        if (result.append_attempt_result.has_value())
        {
            output << "Event append attempt      : reported\n";
        }

        if (result.restriction_resolution_result.has_value())
        {
            output << "Restriction resolution    : reported\n";
        }

        if (!result.barriers.empty())
        {
            output << "\nPre-execution barriers:\n";

            for (const auto& barrier : result.barriers)
            {
                output
                    << "  "
                    << barrier.operation_id.getValue()
                    << " : "
                    << barrierStateName(barrier.state)
                    << '\n';
            }
        }

        if (result.coordination_failure.has_value())
        {
            output << "\nCoordination failure detected.\n";

            output
                << "Operation : "
                << result.coordination_failure->operation_id.getValue()
                << '\n'
                << "Detail    : "
                << result.coordination_failure->detail
                << '\n';
        }
        else
        {
            output << "\nNo coordination failure reported.\n";
        }

        output << '\n';
        return true;
    }

    // ------------------------------------------------------------
    // STATUS
    // ------------------------------------------------------------

    if (command == "status")
    {
        if (tokens.size() != 2)
        {
            printUsageError(
                "status",
                "status <operation-id>",
                output
            );

            return true;
        }

        const runtime::OperationId operation_id{tokens[1]};

        const auto snapshot = runtime_controller_.getOperationResult(operation_id);

        if (!snapshot.has_value())
        {
            output
                << "No registered operation found with ID: "
                << tokens[1]
                << '\n';

            return true;
        }

        output << "\nOperation Status\n";
        output << "----------------\n";

        output
            << "Operation ID : "
            << snapshot->operation_id.getValue()
            << '\n'
            << "Lifecycle    : "
            << lifecycleStateName(snapshot->lifecycle_state)
            << '\n'
            << "Attempts     : "
            << snapshot->attempts.size()
            << '\n';

        if (snapshot->failure_kind.has_value())
        {
            output
                << "Failure kind : "
                << operationFailureKindName(*snapshot->failure_kind)
                << '\n';
        }

        if (snapshot->failure_detail.has_value())
        {
            output
                << "Failure detail: "
                << *snapshot->failure_detail
                << '\n';
        }

        if (!snapshot->attempts.empty())
        {
            output << "\nAttempt History\n";
            output << "---------------\n";

            for (const auto& attempt : snapshot->attempts)
            {
                output
                    << "Attempt number : "
                    << attempt.attempt_number
                    << '\n'
                    << "Attempt ID     : "
                    << attempt.attempt_id.getValue()
                    << '\n'
                    << "Execution      : "
                    << executionStatusName(attempt.status)
                    << '\n';

                if (attempt.verification_outcome.has_value())
                {
                    output
                        << "Verification   : "
                        << verificationOutcomeName(
                            *attempt.verification_outcome
                        )
                        << '\n';
                }
                else
                {
                    output << "Verification   : NOT_RECORDED\n";
                }

                output << '\n';
            }
        }

        return true;
    }

    if (command == "events")
    {
        if (tokens.size() != 1)
        {
           printUsageError("events", "events", output);
           return true;
        }

        runtime::EventLogViewerSession viewer_session{event_history_reader_};

        viewer_session.run(input, output);

        return true;
    }

    // ------------------------------------------------------------
    // UNKNOWN COMMAND
    // ------------------------------------------------------------

    output
        << "Unknown command: "
        << command
        << "\nType 'help' to see available commands.\n";

    return true;
}

} // namespace app::cli
