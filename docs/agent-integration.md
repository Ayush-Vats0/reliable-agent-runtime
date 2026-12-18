# Agent Integration — V1
## Reliable Agent Runtime and Recovery Engine

**Implementation:** V1
**Language:** C++17
**Interface:** `app::RuntimeApplicationInterface`
**Integration model:** In-process C++
**Status:** Limited application-facing interface implemented

---

## 1. Purpose

This document describes how an application-level agent component can interact with the Reliable Agent Runtime through its V1 application-facing interface.

The purpose of the interface is to provide a controlled boundary between an agent's action requests and the Runtime Controller responsible for
processing those requests.

The agent determines what action it wants to perform and specifies its expected outcome.

The Runtime Controller retains responsibility for:

- Request validation.
- Admission decisions.
- Execution restrictions.
- Operation creation and registration.
- Execution authorization.
- Execution coordination.
- Outcome verification.
- Recovery eligibility and coordination.
- Reconciliation.
- Operation lifecycle management.

An agent client does not directly control these internal mechanisms.

V1 provides the foundation for this integration model through `RuntimeApplicationInterface`. It does not yet implement a generalized agent integration framework.

## 2. Application-Facing Interface

The interface is implemented in:

`app/runtime_application_interface.hpp`

Its public API consists of three operations:

```cpp
runtime::ActionProcessingResult submitAction(
    const runtime::ActionIntent& intent
);

runtime::AdvancePendingOperationsResult advancePendingOperations();

std::optional<runtime::OperationSnapshot> getOperationSnapshot(
    const runtime::OperationId& operation_id
) const;
```

### 2.1 submitAction()

Accepts an `ActionIntent` and forwards it to the Runtime Controller for processing.

It returns an `ActionProcessingResult`, containing:

- Processing status.
- Optional OperationId.
- Reason codes.
- Optional admission cooldown remaining time.

The result reports the outcome of request processing. It does not necessarily indicate that environment execution or verification has completed.

### 2.2 advancePendingOperations()

Requests one advancement of pending runtime processing.

It returns an `AdvancePendingOperationsResult`, which can contain:

- Pre-execution event submission results.
- Event reconciliation results.
- Event append attempt results.
- Restriction resolution results.
- Pre-execution barrier snapshots.
- Execution results.
- Verification results.
- Reconciliation results.
- An optional coordination failure.

One advancement does not guarantee that every pending operation reaches a terminal state.

The application client controls when it requests further advancement.

### 2.3 getOperationSnapshot()

Retrieves an optional snapshot for a registered OperationId.

The returned `OperationSnapshot` contains:

- OperationId.
- Current lifecycle state.
- Execution-attempt snapshots.
- Optional failure kind.
- Optional failure detail.

The returned snapshot is a value object. A client can modify its local copy without modifying the Operation or its execution attempts inside the Runtime.

If the requested operation is not registered, the method returns an empty `std::optional`.

## 3. Constructing an ActionIntent

An agent does not submit an environment-specific payload directly to the Runtime Controller.

It constructs an `ActionIntent`, which contains two components:

1. An action payload.
2. An expected-outcome specification.

Both are represented through the common interfaces:

- `runtime::ActionPayload`
- `runtime::ExpectedOutcome`

The ActionIntent stores them using:

```cpp
std::shared_ptr<const runtime::ActionPayload>
std::shared_ptr<const runtime::ExpectedOutcome>
```

This allows the common Runtime request interface to remain independent of concrete environment-specific action classes.

For the Warehouse Environment, V1 provides concrete action payloads and expected-outcome types.

Examples include:

| Action payload | Expected outcome |
|---|---|
| `InspectInventoryAction` | `InventoryQuantityExpectedOutcome` |
| `ReceiveStockAction` | `InventoryQuantityExpectedOutcome` |
| `PickStockAction` | `InventoryQuantityExpectedOutcome` |
| `TransferStockAction` | `TransferExpectedOutcome` |

The environment-specific validator interprets these types and validates their compatibility.

The agent specifies the expected outcome; it does not determine whether that outcome was actually achieved. Verification remains a Runtime-coordinated responsibility.

## 4. Example: Submitting an Inventory Inspection

The following example demonstrates an in-process component submitting an inventory inspection request through the V1 interface.

It uses the actual Warehouse action and expected-outcome types implemented in V1.

### 4.1 Required headers

```cpp
#include "runtime_application_interface.hpp"

#include "runtime/simulated_environment/warehouse_action_payloads.hpp"
#include "runtime/simulated_environment/warehouse_expected_outcomes.hpp"

#include <memory>
```

### 4.2 Constructing and submitting the request

```cpp
void submitInventoryInspection(
    app::RuntimeApplicationInterface& runtime_interface
)
{
    runtime::ActionIntent intent{
        std::make_shared<runtime::warehouse::InspectInventoryAction>(
            "SKU-1",
            "LOCATION-A"
        ),

        std::make_shared<runtime::warehouse::InventoryQuantityExpectedOutcome>(
            "SKU-1",
            "LOCATION-A",
            5
        )
    };

    const runtime::ActionProcessingResult submission =
        runtime_interface.submitAction(intent);

    // Process the returned submission result.
}
```

The request expresses the following:

- Inspect SKU-1 at LOCATION-A.
- The expected inventory quantity is 5.

The request does not contain an OperationId or AttemptId. Those identities are assigned and managed by the Runtime.

## 5. Handling the ActionProcessingResult

The agent-facing component must inspect the processing status rather than assume that every submitted request has been accepted.

The implemented processing statuses are:

| Status | Meaning |
|---|---|
| `REQUEST_REJECTED` | The request was rejected. |
| `VALIDATION_ERROR` | Request validation encountered an error. |
| `RESTRICTION_BLOCKED` | An active execution restriction blocked the request. |
| `RESTRICTION_ASSESSMENT_ERROR` | Restriction assessment encountered an error. |
| `ADMISSION_REJECTED` | Admission policy rejected the request. |
| `ADMISSION_ERROR` | Admission evaluation encountered an error. |
| `ADMISSION_HOLD` | Admission policy placed the request on hold. |
| `PRECONDITION_FAILED` | An environment precondition was not satisfied. |
| `PRECONDITION_ERROR` | Environment precondition checking encountered an error. |
| `OPERATION_CREATION_ERROR` | Operation creation failed. |
| `OPERATION_REGISTRATION_ERROR` | Operation registration failed. |
| `OPERATION_COORDINATION_ERROR` | Operation coordination failed. |
| `PRE_EXECUTION_EVENT_PENDING` | The operation is registered, but the required pre-execution event barrier is not yet confirmed. |
| `OPERATION_ACCEPTED` | The operation was accepted for runtime processing. |

The two statuses relevant to continued processing are:

- `OPERATION_ACCEPTED`
- `PRE_EXECUTION_EVENT_PENDING`

A client should not interpret `PRE_EXECUTION_EVENT_PENDING` as execution authorization.
The required pre-execution event barrier must be confirmed before execution can proceed.

The returned OperationId is optional. A client should check it before attempting to retrieve an operation snapshot.

## 6. Explicit Runtime Advancement

After processing an accepted submission, an application client can request runtime advancement.

For example:

```cpp
if (
    submission.status == runtime::ActionProcessingStatus::OPERATION_ACCEPTED ||
    submission.status == runtime::ActionProcessingStatus::PRE_EXECUTION_EVENT_PENDING
)
{
    const runtime::AdvancePendingOperationsResult advancement =
        runtime_interface.advancePendingOperations();
}
```

The example illustrates one advancement request.

The number and timing of advancement requests are application-level decisions in V1.

The Warehouse CLI follows this policy:

- It performs one advancement after an accepted or pre-execution-event-pending submission.
- It does not automatically run an unlimited advancement loop.
- Further advancement is explicitly requested through the `advance` command.

An in-process agent client may adopt a different scheduling policy, but it must continue to respect the Runtime's execution and lifecycle controls.

Advancement does not transfer execution authority to the client. It requests the Runtime Controller to process eligible pending work.

## 7. Retrieving an Operation Snapshot

After obtaining an OperationId, a client can request the current operation snapshot.

```cpp
if (submission.operation_id.has_value())
{
    const auto snapshot =
        runtime_interface.getOperationSnapshot(
            *submission.operation_id
        );

    if (snapshot.has_value())
    {
        // Inspect the returned local snapshot.
    }
}
```

The snapshot allows the client to inspect the operation's reported state without accessing the Operation Registry or Operation objects directly.

Relevant information includes:

- Lifecycle state.
- Number of execution attempts.
- Attempt identities.
- Attempt numbers.
- Execution statuses.
- Optional verification outcomes.
- Failure classification and detail, when available.

A snapshot represents the state observed when the method was called. It is not a live reference to the internal Operation.

If an operation remains pending, the client may request another advancement and retrieve a new snapshot later.

## 8. Execution, Verification, and Agent Responsibility

The agent's responsibility is to formulate an action request and its expected outcome.

The Runtime's responsibility is to process that request and determine its authoritative execution disposition.

These are separate responsibilities.

An agent must not assume that:

- A submitted action has been executed.
- An accepted request has completed.
- A confirmed execution success implies verification success.
- A verification mismatch automatically permits a retry.
- An unknown execution outcome is safe to retry.
- One runtime advancement guarantees operation completion.

Execution outcomes, execution-effect dispositions, and verification outcomes are separate pieces of information.

The Runtime coordinates their interpretation and applies the configured recovery and reconciliation rules.

In particular, an unresolved execution outcome cannot be treated as a confirmed absence of side effects.

The agent client must not independently create a replacement Operation or bypass the Runtime's recovery controls to repeat an uncertain action.

## 9. Ownership and Lifetime Requirements

`RuntimeApplicationInterface` holds a non-owning reference to `RuntimeController`.

Consequently:

- The Runtime Controller must outlive the interface.
- The interface must outlive any client using it.
- The application composition root must manage these lifetimes.
- An agent-facing component must not retain a reference after the interface is destroyed.

The interface is non-copyable and non-movable.

In the V1 Application implementation:

- Application owns Runtime Controller.
- Application owns RuntimeApplicationInterface.
- RuntimeApplicationInterface holds a reference to Runtime Controller.
- WarehouseCommandHandler receives a reference to RuntimeApplicationInterface.

The member declaration order ensures that RuntimeApplicationInterface is destroyed before Runtime Controller.

The current application composition root constructs the interface and passes it to the Warehouse CLI.

## 10. V1 Interface Limitations

The V1 interface deliberately exposes only three operations:

1. Action submission.
2. Runtime advancement.
3. Operation snapshot retrieval.

The interface does not currently expose:

- A generalized agent registration mechanism.
- Agent lifecycle management.
- Multi-agent coordination.
- Asynchronous completion notifications.
- Event subscription or streaming.
- Direct event-history access through the facade.
- Operation cancellation.
- Direct execution or retry authorization.
- Runtime restriction management.
- Unresolved-operation late-resolution submission.
- Network-facing integration protocols.

The Runtime Controller implements additional internal capabilities, including unresolved-operation resolution.
However, these are not exposed through RuntimeApplicationInterface.

The current Application also keeps its interface member private and wires it to the Warehouse CLI.
It does not yet provide a public injection point for independently developed agent components.

Therefore, the example in this document describes the intended use of the interface by an in-process client that is supplied with a valid interface reference
by its application composition root. It does not claim that an independent agent can already connect to the existing V1 executable.

## 11. V2 Direction

V1 deliberately stops at the limited application-facing interface.

The immediate objective was to establish and verify the Runtime's core reliability mechanisms before expanding the integration surface.

V2 is intended to extend both the runtime and its application-facing interface.

Potential future development areas include:

- A more comprehensive agent integration API.
- Agent registration and lifecycle capabilities.
- Richer operation interaction mechanisms.
- Asynchronous completion and notification facilities.
- Event subscription and observation interfaces.
- Expanded integration and coordination capabilities.

These are future development objectives. They are not part of the current V1 implementation and do not represent finalized V2 requirements.

Any V2 expansion must preserve the central architectural principle established in V1:

**Agent clients request actions; the Runtime retains authority over execution, verification, recovery, and operation lifecycle.**

## 12. Summary

The V1 RuntimeApplicationInterface establishes a narrow in-process C++ boundary between application clients and the Runtime Controller.

It allows a client to:

- Submit an ActionIntent.
- Inspect the action-processing result.
- Request runtime advancement.
- Retrieve an operation snapshot.

It deliberately does not expose internal execution services or Runtime-owned authorization mechanisms.

This provides a controlled foundation for future agent integration while keeping the V1 reliability architecture and its authority boundaries intact.
