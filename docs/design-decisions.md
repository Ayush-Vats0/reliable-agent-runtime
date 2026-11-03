# Architecture Decision Records (ADRs)

## Purpose

This document records significant architectural and engineering decisions made during the design of the Reliable Agent Runtime and Recovery Engine.

Each decision includes its context, the selected approach, its rationale, and its consequences.

These records prevent important design choices from becoming undocumented assumptions during implementation.

---

## ADR-001: Separation of Agent Decision-Making and Reliable Execution

### Status

Accepted

### Context

An autonomous agent decides what action should be performed. However, action execution introduces additional engineering responsibilities, including:

- Input validation.
- Execution control.
- Failure detection.
- Outcome verification.
- Retry safety.
- Recovery coordination.
- Execution logging.

Combining all these responsibilities inside the Agent would tightly couple decision-making with execution reliability.

### Decision

Separate the Agent from the Reliable Agent Runtime.

The Agent is responsible for:

- Selecting actions.
- Defining expected outcomes.
- Consuming structured execution results.
- Making subsequent decisions based on reported results.

The Runtime is responsible for:

- Validating action requests.
- Controlling execution.
- Managing operation identity.
- Verifying execution outcomes.
- Classifying failures.
- Applying retry and recovery policies.
- Reconciling uncertain outcomes.
- Managing execution holds.
- Recording execution events.

The Agent communicates with the execution environment exclusively through the Runtime interface.

### Rationale

This separation creates a reusable execution reliability layer.

An Agent can change its decision-making strategy without requiring changes to the runtime's execution safety mechanisms.

Similarly, the runtime can improve its validation, recovery, and logging mechanisms without embedding those responsibilities into every Agent implementation.

### Consequences

- The Runtime becomes the central execution authority.
- The Agent cannot directly invoke the executor.
- The Agent receives structured operation results.
- Component interfaces must enforce the separation of responsibilities.
- Additional Agent implementations can potentially reuse the same Runtime.

---

## ADR-002: Runtime-Controlled Execution Lifecycle

### Status

Accepted

### Context

An autonomous Agent must not be able to bypass execution safeguards by independently changing operation states or releasing execution holds.

For example, when an operation has an unknown outcome, allowing the Agent to release the hold could permit another action before the original operation has been reconciled.

### Decision

The Runtime Controller is the sole authority responsible for:

- Operation lifecycle transitions.
- Execution authorization.
- Execution hold activation.
- Execution hold release.
- Recovery authorization.
- Reconciliation coordination.

The Agent may submit requests and consume results but cannot independently modify runtime lifecycle state.

### Rationale

A single authority for lifecycle management reduces the risk of inconsistent operation states and unsafe execution.

It also provides one location for enforcing retry limits, reconciliation policies, and execution safety rules.

### Consequences

- Lifecycle transitions must be explicitly implemented and validated.
- Runtime interfaces must prevent direct lifecycle modification by the Agent.
- Execution hold management belongs to the Runtime Controller.
- The Agent cannot bypass a hold by submitting another execution request.

---

## ADR-003: Distinguish Pending, Unknown, Success, and Failure Outcomes

### Status

Accepted

### Context

An executor may accept an operation, complete it, and then fail to deliver its response to the Runtime.

A timeout or missing response therefore does not prove that execution failed.

Treating every missing response as failure could result in duplicate execution.

### Decision

Represent execution status using distinct values:

- `NOT_STARTED`
- `PENDING`
- `SUCCEEDED`
- `FAILED`
- `UNKNOWN`

`PENDING` indicates that execution is still in progress or awaiting a final result.

`UNKNOWN` indicates that the Runtime cannot currently establish whether the operation completed.

Neither status authorizes an automatic retry.

### Rationale

The Runtime must distinguish what actually happened from what it has been able to observe.

This distinction is essential for safe recovery.

### Consequences

- Execution status is separate from lifecycle state.
- Unknown outcomes require reconciliation.
- The Runtime must retain operation identity and status information.
- Tests must simulate missing responses and delayed completion.

---

## ADR-004: Reconcile Existing Operations Before Retrying

### Status

Accepted

### Context

A missing response can occur after the executor has already performed the requested action.

Submitting the action again without checking the original operation could duplicate its effect.

### Decision

Every logical operation receives a unique operation ID.

When an outcome becomes uncertain, the Runtime queries the status of the specific execution attempt using both its operation ID and attempt ID.

The Runtime must not blindly resubmit an operation with an unknown outcome.

A retry may be considered only after the original operation's status has been established and the Recovery Policy has determined that another attempt is safe.

### Rationale

Reconciliation provides evidence about the original operation instead of assuming that a missing response means execution failure.

### Consequences

- The executor must support status lookup by operation ID and attempt ID.
- Operation records must be retained in memory during the initial implementation.
- Duplicate submissions must be detected.
- Retry safety must be evaluated explicitly.
- Reconciliation must have a bounded query limit.

---

## ADR-005: Conservative Execution Hold for Unresolved Operations

### Status

Accepted

### Context

When an operation has an unknown outcome, allowing additional agent actions could create unsafe dependencies or inconsistent environment state.

The first implementation does not support independent concurrent operations or dependency-aware execution.

### Decision

The Runtime activates a global execution hold when an operation enters an unresolved-outcome reconciliation path.

While the hold is active, new Agent action submissions are rejected.

The Runtime releases the hold only after reconciliation establishes a safe condition for continued execution.

### Rationale

A conservative global hold simplifies the initial implementation and reduces the possibility of subsequent actions depending on an uncertain result.

### Consequences

- The initial implementation permits only one active operation at a time.
- The Runtime must control hold activation and release.
- The Agent cannot bypass an active hold.
- Independent-operation scheduling is deferred.

---

## ADR-006: Deterministic Simulated Environment

### Status

Accepted

### Context

Integrating an actual LLM, external service, or distributed execution environment would introduce unnecessary dependencies and nondeterministic behavior during the initial engineering phase.

The primary objective is to demonstrate reliable execution control and recovery.

### Decision

Use a deterministic simulated environment for the initial implementation.

The environment will support controlled outcomes and deterministic fault injection, including:

- Successful execution.
- Confirmed execution failure.
- Delayed completion.
- Lost or missing execution response.
- Unknown operation outcome.
- Duplicate operation submission.
- Reconciliation success and failure.

### Rationale

Deterministic behavior allows the runtime's execution and recovery logic to be tested repeatedly without relying on external systems.

It also isolates runtime reliability from Agent intelligence or external service availability.

### Consequences

- No actual LLM inference is required.
- Fault scenarios can be reproduced in automated tests.
- The simulated environment can be extended without changing the fundamental runtime architecture.
- Results demonstrate prototype behavior, not production reliability against real infrastructure failures.

---

## ADR-007: In-Memory Operation Records for Version 1

### Status

Accepted

### Context

Persistent storage would add implementation complexity before the core execution lifecycle and recovery behavior have been validated.

### Decision

Use in-memory operation records for the initial implementation.

Each record will retain the information needed to identify an operation, track its lifecycle and execution status, and support reconciliation during the process lifetime.

### Rationale

This is sufficient to demonstrate operation tracking, duplicate detection, and bounded reconciliation within a single process.

### Consequences

- Operation records are lost when the process terminates.
- Recovery across process restarts is not supported.
- Persistent storage may be considered in a future extension.
- The project must not claim durable recovery guarantees.

---

## ADR-008: Single-Process, Sequential Execution for Version 1

### Status

Accepted

### Context

Concurrency and distributed execution introduce additional problems, including synchronization, race conditions, shared-state management, and distributed consistency.

These are not necessary to demonstrate the initial runtime reliability requirements.

### Decision

Implement the initial runtime as a single-process, sequential C++17 application.

Only one operation may be actively processed at a time.

### Rationale

Sequential execution makes lifecycle transitions and recovery behavior easier to reason about and test.

It allows the initial project to concentrate on correctness of execution control rather than concurrency infrastructure.

### Consequences

- No concurrent operation scheduler is required.
- No multithreaded execution is required.
- The global execution hold is sufficient for Version 1.
- Concurrency and distributed execution remain future extensions.

## ADR-009: Separate Logical Operation Identity from Attempt Identity

### Status

Accepted

### Context

A logical operation may require multiple execution attempts.

Using only one operation identifier for both the logical operation and every executor invocation makes retry history and duplicate detection ambiguous.

### Decision

Each logical operation receives a unique `operation_id`.

Each executor invocation receives a distinct `attempt_id`.

Retries retain the original operation ID but use a new attempt ID.

Duplicate detection applies to repeated submissions of the same attempt.

Reconciliation identifies the specific attempt whose outcome is uncertain.

### Rationale

This separates the identity of the requested action from the identity of an individual execution attempt.

It allows the runtime to distinguish duplicate delivery from an authorized retry.

### Consequences

- Operation records maintain attempt history.
- Event logs identify both operation and attempt.
- Status reconciliation can target a specific attempt.
- The executor must distinguish duplicate attempts from new authorized attempts.

---

## Decision Review

These decisions define the initial implementation boundary.

Any proposed change that affects execution authority, operation identity, retry safety, lifecycle transitions, or recovery behavior must be reviewed against the requirements and architecture documents before implementation.
