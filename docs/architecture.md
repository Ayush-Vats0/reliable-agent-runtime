# Implemented System Architecture
## Reliable Agent Runtime and Recovery Engine

**Implementation:** V1
**Language:** C++17
**Architecture baseline:** v0.2 — Frozen Design Baseline
**Status:** V1 implementation

---

## 1. Purpose

This document describes the architecture implemented in V1 of the Reliable Agent Runtime and Recovery Engine.

The system separates agent decision-making from the reliability responsibilities associated with executing agent actions.

An agent determines what action it wants to perform and specifies its expected outcome.
The Runtime Controller coordinates the processing and execution of that request, maintains authoritative operation state, coordinates verification and recovery,
and reports structured results.

The V1 implementation demonstrates these responsibilities using a deterministic Warehouse Simulator and an interactive command-line application.

The architecture is organized around three principal boundaries:

1. **Application boundary:** Provides controlled access to the runtime for application clients.
2. **Runtime boundary:** Owns operation lifecycle, execution authorization, and recovery coordination.
3. **Environment boundary:** Provides environment-specific validation, execution, and verification capabilities.

This document describes implemented V1 behavior. The frozen v0.2 design documents remain the authoritative record of the approved design decisions and requirements.

## 2. Architectural Overview

The application is organized into the following logical layers:

```
+-------------------------------------------------------------+
|                     APPLICATION LAYER                       |
|                                                             |
|                 Application Composition Root                |
|                                                             |
|  Warehouse CLI                                              |
|       |                                                     |
|       v                                                     |
|  RuntimeApplicationInterface                                |
|       |                                                     |
|       v                                                     |
|  Runtime Controller                                         |
|                                                             |
|  Event Log Viewer ---> IEventHistoryReader                  |
+-------------------------------|-----------------------------+
                                |
                                v
+-------------------------------------------------------------+
|                       RUNTIME LAYER                         |
|                                                             |
|                    Runtime Controller                       |
|                                                             |
|    +----------------+       +----------------------+        |
|    | Restriction    |       | Admission Controller |        |
|    | Registry       |       +----------------------+        |
|    +----------------+                                       |
|                                                             |
|    +----------------+       +----------------------+        |
|    | Operation      |       | Action Executor      |        |
|    | Registry       |       +----------|-----------+        |
|    +----------------+                  |                    |
|                                       v                     |
|    +----------------+       +----------------------+        |
|    | Recovery Policy|       | Event Logger         |        |
|    +----------------+       +----------|-----------+        |
|                                       |                     |
|    +------------------------+         |                     |
|    | Reconciliation         |         |                     |
|    | Coordinator            |         |                     |
|    +------------------------+         |                     |
+---------------------------------------|---------------------+
                                        |
                                        v
+-------------------------------------------------------------+
|                  ENVIRONMENT INTEGRATION                    |
|                                                             |
|  +------------------+  +----------------+  +-------------+  |
|  | Environment      |  | Environment    |  | Environment |  |
|  | Validator        |  | Execution Port |  | Verifier    |  |
|  +------------------+  +-------|--------+  +-------------+  |
|                                |                            |
|                                v                            |
|                       Warehouse Simulator                   |
+-------------------------------------------------------------+

Event storage:
  Event Logger ---> IEventStorage ---> InMemoryEventStorage
  Event Log Viewer ----------------> IEventHistoryReader
```

The diagram represents logical responsibilities and relationships. It is not intended to imply that every component communicates directly with every other component.

The Runtime Controller coordinates the internal runtime workflow. The Action Executor invokes the environment execution capability.
The environment verifier evaluates execution evidence independently of execution status.

## 3. Application Layer

### 3.1 Application Composition Root

`app::Application` is the application composition root.

It constructs and owns the infrastructure and runtime components required by the executable.

Its responsibilities include:

- Initializing the application infrastructure.
- Constructing the event storage and Event Logger.
- Initializing the Admission Controller.
- Constructing the Warehouse Environment Integration.
- Binding the Action Executor to the environment execution port.
- Constructing the Runtime Controller.
- Constructing the RuntimeApplicationInterface.
- Starting the interactive command loop.

The application owns the Runtime Controller through a `std::unique_ptr`.

It also owns the RuntimeApplicationInterface through a separate `std::unique_ptr`.

The interface holds a non-owning reference to the Runtime Controller.

The declaration and construction order ensure that the interface is destroyed before the Runtime Controller it references.

### 3.2 RuntimeApplicationInterface

The V1 application-facing interface is implemented in:

`app/runtime_application_interface.hpp`

It provides three public operations:

| Method | Responsibility |
|---|---|
| `submitAction()` | Submit an ActionIntent to the runtime. |
| `advancePendingOperations()` | Advance pending runtime processing. |
| `getOperationSnapshot()` | Retrieve an operation snapshot by OperationId. |

The interface delegates these operations to the Runtime Controller.

It does not own the Runtime Controller and does not independently implement execution or recovery logic.

The interface is deliberately narrow. It does not expose the Runtime Controller's complete public API or internal runtime services.

In particular, application clients do not receive direct access to:

- Action Executor.
- Operation Registry.
- Restriction Registry.
- Admission Controller.
- Event Logger internals.
- Runtime lifecycle mutation or execution authorization mechanisms.

The Runtime Controller remains the internal authority.

The interface establishes a controlled in-process application boundary for V1. It is not yet a generalized agent integration framework.

### 3.3 Warehouse Command Handler

`app::cli::WarehouseCommandHandler` implements the interactive warehouse command handling.

It receives:

- A reference to RuntimeApplicationInterface.
- A read-only Warehouse Simulator reference.
- An event history reader reference.

It uses the application-facing interface for action submission, runtime advancement, and operation snapshot retrieval.

The handler does not directly depend on Runtime Controller.

The inventory command uses the read-only Warehouse Simulator view. It does not create an Operation or submit an ActionIntent.

The Event Log Viewer uses the event history reader rather than direct access to Event Logger internals.

### 3.4 Command Loop

`app::cli::CommandLoop` manages the interactive terminal session.

Its responsibilities include:

- Reading user commands.
- Passing commands to WarehouseCommandHandler.
- Managing command history.
- Handling terminal input and control characters.
- Maintaining the interactive session until termination is requested.

The command loop is an application interaction component. It does not own runtime execution authority.

## 4. Runtime Layer

### 4.1 Runtime Controller

`runtime::RuntimeController` is the central runtime orchestration component.

It coordinates the processing of action requests and maintains authoritative operation state.

Its principal responsibilities include:

- Processing ActionIntent submissions.
- Coordinating request validation.
- Assessing execution restrictions.
- Coordinating Admission Control.
- Checking mutable environment preconditions.
- Assigning operation and attempt identities.
- Creating and registering Operations.
- Coordinating pre-execution event barriers.
- Issuing execution authorization.
- Coordinating execution and verification.
- Managing operation lifecycle transitions.
- Coordinating recovery and reconciliation.
- Managing unresolved-operation holds.
- Managing executor-health restrictions.
- Processing authoritative late-resolution updates.
- Returning structured processing and advancement results.

The Runtime Controller is the sole authority for operation lifecycle management, execution authorization, and Runtime-owned execution restriction management.

Its public runtime operations include:

- `processAction()`
- `advancePendingOperations()`
- `getOperationResult()`
- `resolveUnresolvedOperation()`

Not all of these operations are exposed through the V1 RuntimeApplicationInterface.

### 4.2 ActionIntent

`runtime::ActionIntent` is the common request envelope submitted by an application client or agent.

It contains:

- An environment-specific action payload.
- An expected-outcome specification.

The common request model does not contain Runtime-assigned operation or attempt identities.

It does not allow the submitting client to specify:

- OperationId.
- AttemptId.
- Attempt number.
- Lifecycle state.
- Execution status.
- Execution authorization.

The payload and expected outcome use immutable shared ownership through const-qualified pointers.

Environment-specific components interpret the concrete payload and expected-outcome representations.

### 4.3 Request Validation

Request validation is coordinated by the Runtime Controller through the configured Environment Validator.

Validation includes checking the request structure, supported action type, parameters, identifiers, expected-outcome structure,
and compatibility between the action and expected outcome.

The validator produces validated representations and an environment-neutral policy context.

Validation does not authorize execution.

### 4.4 Admission Control

The Admission Controller evaluates configured policies against the policy context produced by request validation.

The supported policy outcomes are:

- `PASS`
- `REJECT`
- `HOLD`
- `ERROR`

The Runtime Controller validates and enforces the resulting admission decision.

An active execution restriction that blocks a request is assessed before Admission Control is invoked.

Requests that are rejected, held, or encounter an admission evaluation error do not create a registered Operation.

### 4.5 Restriction Registry

The Restriction Registry maintains Runtime execution restrictions and their records.

The Registry is constructed and owned by the Application composition root. Runtime Controller holds a reference to it and coordinates its use.

The Registry:

- Maintains restriction records.
- Assesses active restrictions.
- Reports whether individual restrictions block execution.
- Processes restriction registration, release, and expiration through its controlled interfaces.
- Maintains pending event transactions associated with restriction state changes.

The Runtime Controller retains authority over the runtime decisions that require restriction activation, release, or resolution.
These operations use the appropriate authorization mechanisms.

The distinction is important: Application owns the Registry object, the Registry owns its restriction records, and Runtime Controller
coordinates the runtime's restriction decisions.

### 4.6 Operation and Operation Registry

An Operation represents one logical action request accepted for processing beyond the pre-registration gates.

It owns:

- OperationId.
- Original ActionIntent.
- Validated action.
- Validated expected outcome.
- Lifecycle state.
- Execution-attempt records.

The Operation Registry is the authoritative owner of registered Operation objects.

The Runtime Controller coordinates Operation creation and registration.

An Operation represents the logical action across its execution attempts. A retry does not create a new logical Operation.

### 4.7 ExecutionAttempt

An ExecutionAttempt represents one authorized execution attempt associated with an Operation.

It retains:

- AttemptId.
- OperationId.
- Attempt number.
- Execution status.

Attempt numbering starts at 1 and increments for authorized retries.

A retry retains the original OperationId and receives a new AttemptId.

Attempt records remain associated with their owning Operation.

The Runtime Controller controls attempt creation and status-update authorization.

### 4.8 Action Executor

The Action Executor is a Runtime-side execution coordinator.

It receives Runtime-authorized execution requests and invokes the configured Environment Execution Port.

Its responsibilities include:

- Coordinating execution attempts.
- Invoking the environment execution capability.
- Returning execution results and evidence.
- Supporting queries for existing attempts.
- Preventing duplicate execution of the same AttemptId.

It does not own the Operation Registry or independently authorize retries.

It does not control Operation lifecycle state or Runtime restrictions.

### 4.9 Verification

Verification is a separate stage from execution.

The Environment Verifier evaluates the validated expected outcome against execution evidence.

The verification outcomes include:

- `MATCH`
- `MISMATCH`
- `UNABLE_TO_VERIFY`
- `NOT_APPLICABLE`
- `ERROR`

Execution status and verification outcome are separate dimensions.

For example, execution can be confirmed successful while verification reports a mismatch.

A verification mismatch does not rewrite a successful execution status into an execution failure.

### 4.10 Recovery and Reconciliation

The Recovery Policy evaluates whether a failed or otherwise unresolved execution scenario is eligible for recovery.

It considers the failure classification, retry safety, and configured retry limits.

The Runtime Controller retains final authority over whether another execution attempt may be created and authorized.

The Reconciliation Coordinator handles bounded querying of uncertain execution outcomes.

Reconciliation targets the original Operation and exact uncertain Attempt.

The Runtime distinguishes three execution-effect dispositions:

| Effect disposition | Retry safety interpretation |
|---|---|
| `NO_EFFECT_CONFIRMED` | Safe to consider for retry evaluation. |
| `EFFECT_CONFIRMED` | Unsafe to retry. |
| `EFFECT_UNKNOWN` | Retry safety is not established. |

A confirmed effect is unsafe to retry. An unknown effect does not establish retry safety and therefore cannot authorize another attempt while uncertainty remains.

An unresolved execution outcome requires reconciliation against the exact original Operation and Attempt.
If reconciliation establishes a definitive result with `NO_EFFECT_CONFIRMED`, the Recovery Policy may evaluate retry eligibility,
subject to the failure classification, configured attempt limit, and Runtime authorization.

Only a confirmed no-effect disposition can be considered safe for retry evaluation. This does not automatically authorize a retry.

### 4.11 Event Logger and Event Storage

The Event Logger provides the centralized event append gateway used by Runtime components.

It implements `IEventLoggerRuntimeService`, which combines event submission, completion-status queries, append processing, and event reconciliation capabilities.

Its responsibilities include:

- Event creation and submission.
- Event validation.
- Event append processing.
- Append status reporting.
- Completion-status queries.
- Event append cooldown behavior.
- Reconciliation of pending event appends.

Runtime components use the shared event gateway rather than bypassing it with direct storage writes.

The Event Logger delegates committed event storage to the configured `IEventStorage` implementation.

In V1, the application configures `InMemoryEventStorage`. This component implements both `IEventStorage` and `IEventHistoryReader`.

These interfaces provide two distinct access paths:

- The Event Logger uses `IEventStorage` for committed event persistence and queries.
- The Event Log Viewer uses `IEventHistoryReader` to retrieve committed event-history snapshots.

The pre-execution event barrier is an important execution safety boundary. Runtime Controller must not authorize execution while the
required pre-execution event append remains unconfirmed.

The Event Log Viewer provides live snapshot refresh and historical event inspection through the read-oriented interface.
It does not require direct access to Event Logger internals.

## 5. Environment Layer

### 5.1 Environment Integration

The Environment Integration groups three environment-specific capabilities:

1. Environment Validator.
2. Environment Execution Port.
3. Environment Verifier.

The Runtime Controller uses the integration contracts without depending on Warehouse Simulator implementation details.

V1 configures one Environment Integration during application initialization.

Dynamic environment routing and plugin loading are not implemented.

### 5.2 Warehouse Environment Validator

The Warehouse Environment Validator interprets warehouse action payloads and expected outcomes.

It validates action requests and produces validated representations for the Runtime.

It also checks mutable environment preconditions, including inventory availability and location capacity constraints.

### 5.3 Warehouse Execution Port

The Warehouse Execution Port implements the environment execution contract for warehouse actions.

It interacts with the Warehouse Simulator and returns execution results and evidence.

It maintains an in-memory execution receipt/ledger keyed by AttemptId.

This ledger supports attempt lookup and prevents duplicate simulator side effects for the same AttemptId.

The ledger is environment-side execution evidence. It does not replace the Runtime's authoritative Operation and attempt records.

The ledger does not provide deduplication guarantees across process restarts.

### 5.4 Warehouse Environment Verifier

The Warehouse Environment Verifier evaluates warehouse expected outcomes against execution evidence.

It reports verification results without independently changing Runtime lifecycle state or authorizing recovery.

### 5.5 Warehouse Simulator

The Warehouse Simulator is the deterministic V1 environment.

It models:

- Registered SKUs.
- Registered warehouse locations.
- Inventory quantities associated with SKU-location pairs.
- Fixed location capacity.

It supports four action types:

- `INSPECT_INVENTORY`
- `RECEIVE_STOCK`
- `PICK_STOCK`
- `TRANSFER_STOCK`

A transfer is atomic: source and destination inventory updates either both occur or neither occurs.

The simulator provides deterministic warehouse outcomes for the supported
action types. Controlled execution-port test implementations are also used
in Runtime integration tests to exercise uncertain execution outcomes,
failure conditions, and reconciliation behavior.

## 6. Action Processing and Execution Flow

The following sequence describes the principal V1 action-processing path.

1. An application client submits an ActionIntent through RuntimeApplicationInterface.
2. RuntimeApplicationInterface forwards the request to Runtime Controller.
3. Runtime Controller performs common request-envelope checks.
4. The Environment Validator validates the action and expected outcome.
5. Runtime Controller assesses active execution restrictions.
6. If a blocking restriction exists, the request is held without invoking Admission Control.
7. Admission Control evaluates the validated policy context.
8. Runtime Controller validates and enforces the admission result.
9. The Environment Validator checks mutable environment preconditions.
10. Runtime Controller assigns an OperationId.
11. An Operation is created and registered.
12. An ExecutionAttempt is created with Runtime-controlled identity and status.
13. Required pre-execution events are submitted through the shared event gateway.
14. Runtime Controller waits for the required event barrier to be confirmed.
15. Once the barrier permits execution, Runtime Controller issues execution authorization.
16. The Action Executor invokes the Environment Execution Port.
17. The execution result and evidence are returned to the Runtime.
18. Runtime Controller coordinates attempt status updates and verification.
19. Recovery or reconciliation is performed when required and permitted.
20. The Runtime determines the authoritative operation disposition.
21. The application client can retrieve the resulting operation snapshot.

The process may span multiple calls to `advancePendingOperations()`. One advancement does not imply that every pending operation has reached a terminal state.

The V1 CLI performs one advancement after an action submission that reaches the accepted or pre-execution-event-pending processing statuses.
Further processing is explicitly requested through the `advance` command.

## 7. Authority and Data Ownership

The architecture maintains explicit ownership and authority boundaries.

| Concern | Authority or owner |
|---|---|
| Application composition | Application |
| Runtime lifecycle coordination | Runtime Controller |
| Operation identity assignment | Runtime Controller |
| Operation ownership | Operation Registry |
| Attempt creation and authorization | Runtime Controller |
| Attempt-local status invariant | ExecutionAttempt |
| Admission policy evaluation | Admission Controller |
| Restriction records | Restriction Registry |
| Environment-specific execution | Environment Execution Port |
| Execution coordination | Action Executor |
| Outcome evaluation | Environment Verifier |
| Recovery eligibility evaluation | Recovery Policy |
| Reconciliation coordination | Runtime Controller and Reconciliation Coordinator |
| Event append gateway | Event Logger |
| Warehouse inventory state | Warehouse Simulator |

Application clients may submit requests and inspect reported results. They do not receive authority to mutate the Runtime's internal state or
bypass its execution controls.

## 8. Identity and Execution Safety

Each logical Operation has a Runtime-assigned OperationId.

Each execution attempt has a Runtime-assigned AttemptId and attempt number.

These identities correlate execution requests, results, verification, reconciliation, and event records.

A retry retains the logical OperationId but receives a new AttemptId.

The execution port must not repeat a simulator side effect when it receives a duplicate request for an already-recorded AttemptId.

Reconciliation targets the exact uncertain attempt rather than treating the logical Operation as an undifferentiated execution request.

Execution authorization is issued by Runtime Controller and is bound to the relevant operation, attempt, and validated action context.

ValidatedAction is not an execution authorization token.

## 9. V1 Deployment and Execution Model

V1 is a single-process, sequential application.

Its application executable composes the Runtime and Warehouse Simulator in one process.

The current implementation uses:

- C++17.
- CMake.
- One configured Warehouse Environment Integration.
- In-memory event storage.
- An in-memory simulator-side execution receipt/ledger.
- A sequential command-line interaction model.

V1 does not implement distributed execution, concurrent multi-agent processing, persistent event storage, network-facing interfaces, or external LLM integration.

## 10. V1 Application Interface Boundary

The RuntimeApplicationInterface is intentionally limited to three application-facing operations:

- Action submission.
- Explicit advancement of pending runtime processing.
- Operation snapshot retrieval.

This boundary was selected to establish a safe and understandable application integration point without exposing internal Runtime Controller responsibilities.

It is sufficient for the V1 Warehouse CLI and provides a foundation for future in-process agent clients.

However, it does not yet constitute a comprehensive agent integration API.

V1 does not expose a generalized asynchronous notification mechanism, event subscription API, multi-agent coordination interface,
or network integration protocol through this facade.

The project deliberately stops at this boundary in V1.

Expansion of the application-facing interface and the broader integration architecture is reserved for future V2 development.

## 11. Relationship to the Frozen Design Baseline

The following documents remain the frozen v0.2 design baseline:

- `docs/v0.2/architecture_v0.2.md`
- `docs/v0.2/requirements_v0.2.md`
- `docs/v0.2/state-machine_v0.2.md`
- `docs/v0.2/design-decisions_v0.2.md`

This implementation architecture document does not replace or modify those records.

The frozen documents capture the approved design. This document explains how the V1 implementation is organized and how the application-facing layer was
added to make the runtime usable through a controlled client boundary.

Where a distinction is necessary, the frozen design baseline describes the intended architectural constraints,
while this document describes the implemented V1 structure and its explicit limitations.
