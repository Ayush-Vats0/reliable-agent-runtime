# Architecture Decision Records (ADRs)
## Reliable Agent Runtime and Recovery Engine

**Version:** 0.2 — Frozen Design Baseline

## Purpose

This document records significant architectural and engineering decisions made during the design of the Reliable Agent Runtime and Recovery Engine.

Each decision includes its context, selected approach, rationale, and consequences.

These records prevent important design choices from becoming undocumented assumptions during implementation.

---

## ADR-001: Separation of Agent Decision-Making and Reliable Execution

### Status

Accepted

### Context

An Agent decides what action should be performed. Reliable execution introduces additional responsibilities, including validation, execution control, 
failure detection, outcome verification, retry safety, recovery, and event logging.

Combining these responsibilities inside the Agent would tightly couple decision-making with execution reliability.

### Decision

Separate the Agent from the Reliable Agent Runtime.

The Agent selects actions, defines expected outcomes, consumes structured execution results, and makes subsequent decisions.

The Runtime validates requests, controls execution, manages identity, verifies outcomes, classifies failures, applies recovery policies, 
reconciles uncertain outcomes, manages restrictions, and records events.

The Agent communicates with the execution environment exclusively through the Runtime interface.

### Rationale

This creates a reusable execution reliability layer independent of the Agent's decision-making strategy.

### Consequences

- Runtime is the central execution authority.
- Agent cannot directly invoke the executor.
- Agent receives structured operation results.
- Component interfaces must enforce the separation.

---

## ADR-002: Runtime-Controlled Execution Lifecycle

### Status

Accepted

### Context

An Agent must not bypass execution safeguards by independently changing Operation state or releasing restrictions.

### Decision

Runtime Controller is the sole authority responsible for:

- Operation lifecycle transitions.
- Execution authorization.
- Restriction activation and release.
- Recovery authorization.
- Reconciliation coordination.

### Rationale

A single authority reduces inconsistent states and unsafe execution.

### Consequences

- Lifecycle transitions must be explicitly validated.
- Agent cannot directly modify lifecycle state.
- Runtime Controller controls execution restrictions and authorization.

---

## ADR-003: Distinguish Pending, Unknown, Success, and Failure Outcomes

### Status

Accepted

### Context

An executor may perform an action and then fail to deliver its response. A timeout or missing response does not prove execution failure.

### Decision

ExecutionStatus uses:

- `NOT_STARTED`
- `PENDING`
- `SUCCEEDED`
- `FAILED`
- `UNKNOWN`

`PENDING` means execution is ongoing or awaiting completion.

`UNKNOWN` means the Runtime cannot establish whether execution occurred or completed.

Neither status authorizes an automatic retry.

### Rationale

The Runtime must distinguish what happened from what it has been able to observe.

### Consequences

- Execution status is separate from lifecycle state.
- Unknown outcomes require reconciliation.
- Attempt identity and status information must be retained.

---

## ADR-004: Reconcile Existing Operations Before Retrying

### Status

Accepted

### Context

A missing response can occur after the executor has already performed the requested action. 
Resubmitting without checking the original attempt could duplicate its effect.

### Decision

Every logical Operation receives a unique OperationId.

Every execution attempt receives a distinct AttemptId.

When an outcome becomes uncertain, Runtime queries the specific attempt using its OperationId and AttemptId.

The Runtime must not blindly resubmit an operation with an unknown outcome.

A retry may be considered only after the original attempt's status has been established and Recovery Policy determines that another attempt is safe.

The Warehouse Simulator's Environment Execution Port shall
maintain an in-memory execution receipt/ledger keyed by AttemptId.

The receipt/ledger shall record the simulator-side execution
disposition and available evidence required for:

- Status queries for an existing attempt.
- Duplicate side-effect prevention for the same AttemptId.
- Reconciliation of an uncertain execution response.

The receipt/ledger is execution-side evidence and deduplication
support. It is not the authoritative Runtime attempt record.

The Operation remains the authoritative Runtime-owned record
of lifecycle state, execution status, and attempt history.

The receipt/ledger does not provide deduplication guarantees
across process restarts.

### Rationale

Reconciliation provides evidence about the original attempt rather than assuming that a missing response means failure.

### Consequences

- Executor supports status lookup for existing attempts.
- Attempt records are retained in memory during V1.
- Duplicate submissions are detected.
- Retry safety is evaluated explicitly.
- Reconciliation is bounded.
- The Environment Execution Port maintains its own simulator-side
  receipt/ledger for AttemptId-based execution lookup.
- The receipt/ledger does not replace Operation-owned attempt records.
- Duplicate execution requests for the same AttemptId must not
  repeat an already-recorded simulator side effect.
- V1 receipt/ledger data is lost on process restart.

---

## ADR-005: Conservative Execution Hold for Unresolved Operations

### Status

Accepted

### Context

When an operation has an unknown outcome, allowing additional Agent actions could create unsafe dependencies or inconsistent environment state.

V1 does not support independent concurrent operations or dependency-aware scheduling.

### Decision

An unresolved operation activates an execution hold that blocks new Agent actions.

While the unresolved-operation hold is active, new requests receive HOLD and are neither executed nor queued.

### Rationale

A conservative hold simplifies V1 and prevents subsequent actions from depending on an uncertain result.

### Consequences

- V1 processes one active operation at a time.
- Runtime Controller controls hold activation and release.
- Agent cannot bypass an active hold.
- Independent-operation scheduling is deferred.

This decision is consistent with ADR-011: the unresolved-operation hold is one independently identifiable restriction. Other restrictions remain separately tracked.

---

## ADR-006: Deterministic Simulated Environment

### Status

Accepted — amended by ADR-015

### Context

Actual LLM inference, external services, or distributed execution would introduce unnecessary dependencies and nondeterministic behavior 
during the initial engineering phase.

### Decision

Use a deterministic simulated environment for V1.

The concrete environment is the Warehouse Simulator defined in ADR-015.

The simulator supports controlled execution outcomes and fault injection, including:

- Successful execution.
- Confirmed execution failure.
- Pending execution.
- Lost or missing execution response.
- Unknown execution outcome.
- Duplicate attempt submission.
- Reconciliation success and failure.
- Verification mismatch.

Location capacity is aggregate capacity across all registered
SKUs at that location.

The total quantity of all SKUs stored at a location shall not
exceed that location's fixed capacity.

The simulator shall enforce this aggregate capacity during
stock receipt and stock transfer.

### Rationale

Deterministic behavior allows Runtime execution and recovery logic to be exercised repeatedly without relying on external systems.

### Consequences

- No actual LLM inference is required.
- Fault scenarios are reproducible.
- The simulator can be extended without changing Runtime authority.
- Results demonstrate prototype behavior, not production reliability.

---

## ADR-007: In-Memory Operation Records for Version 1

### Status

Accepted

### Context

Persistent storage would add implementation complexity before the core execution lifecycle and recovery behavior have been validated.

### Decision

Use in-memory Operation records for V1.

Each Operation retains the information required to identify it, track lifecycle and attempts, and support reconciliation during the process lifetime.

### Rationale

In-memory records are sufficient to demonstrate operation tracking, duplicate detection, and bounded reconciliation within one process.

### Consequences

- Operation records are lost when the process terminates.
- Recovery across process restarts is not supported.
- Persistent storage may be considered in a future extension.
- V1 does not claim durable recovery guarantees.

---

## ADR-008: Single-Process, Sequential Execution for Version 1

### Status

Accepted

### Context

Concurrency and distributed execution introduce synchronization, race conditions, shared-state management, and distributed consistency concerns.

### Decision

Implement V1 as a single-process, sequential C++17 application.

Only one operation may be actively processed at a time.

The Runtime tracks execution restrictions independently while enforcing the sequential execution boundary.

### Rationale

Sequential execution makes lifecycle transitions and recovery behavior easier to reason about.

### Consequences

- No concurrent operation scheduler is required.
- No multithreaded execution is required.
- Execution remains sequential.
- Concurrency and distributed execution are future extensions.

---

## ADR-009: Separate Logical Operation Identity from Attempt Identity

### Status

Accepted

### Context

A logical Operation may require multiple execution attempts.

Using one identifier for the Operation and all executor invocations makes retry history and duplicate detection ambiguous.

### Decision

Each logical Operation receives a unique OperationId.

Each executor invocation receives a distinct AttemptId.

Retries retain the original OperationId but use a new AttemptId and incremented attempt number.

Duplicate detection applies to repeated submission of the same attempt.

Reconciliation identifies the specific uncertain attempt.

### Rationale

This separates the identity of the requested action from the identity of an individual execution attempt.

### Consequences

- Operation records maintain attempt history.
- Events identify both Operation and Attempt.
- Status reconciliation targets a specific attempt.
- Executor distinguishes duplicate attempts from authorized retries.

---

## ADR-010: Runtime-Controlled Admission Control

### Status

Accepted

### Context

Every new Agent action request must be evaluated before execution.

A structurally valid action may be temporarily unsafe because of an unresolved operation, executor-health condition, cooldown, or another Runtime restriction.

### Decision

Runtime Controller owns Admission Control and evaluates every new Agent action request.

The externally visible admission decisions are:

- `ACCEPT`
- `REJECT`
- `HOLD`

The existing policy evaluation result uses:

- `PASS`
- `REJECT`
- `HOLD`
- `ERROR`

`PASS` maps to the Runtime admission decision `ACCEPT`.

`ERROR` represents an Admission Control evaluation error; it is not an additional normal admission decision.

A HOLD request is not queued in V1.

Any later submission undergoes fresh admission evaluation.

### Rationale

This separates request validity and policy compliance from operation lifecycle management.

### Consequences

- Every new Agent request passes through admission evaluation unless a blocking restriction causes an earlier HOLD.
- Invalid or unauthorized requests are rejected.
- Temporarily restricted requests receive HOLD.
- Held requests are not silently queued.
- Runtime Controller retains final admission and execution authority.

---

## ADR-011: Independent Execution Holds and Cooldown Policies

### Status

Accepted

### Context

A single global execution-hold flag cannot adequately represent multiple independent reasons that may prevent execution.

Resolving an unresolved operation must not automatically release an executor-health or cooldown restriction.

### Decision

Runtime Controller manages independently identifiable execution restrictions.

V1 recognizes:

- Unresolved-operation hold.
- Executor-health hold.
- Active cooldown restriction.
- Other applicable Runtime policy restrictions.

Resolving one restriction does not automatically release another.

V1 uses deterministic cooldown values:

| Trigger | Cooldown |
|---|---:|
| Late operation resolution | 30 seconds |
| Repeated executor failures or simulated health problems | 60 seconds |

These values are prototype parameters and are not production-validated thresholds.

Cooldown expiration makes a new request eligible for Admission Control. It does not authorize execution.

### Rationale

Independent restrictions prevent one resolved condition from accidentally removing another safety control.

Deterministic cooldowns make V1 predictable.

### Consequences

- Runtime tracks restriction reasons independently.
- Restriction release conditions are independent.
- Cooldown expiration does not bypass admission.
- Agent receives applicable cooldown information.
- Actual infrastructure monitoring and dynamic cooldown recommendations remain future extensions.

---

## ADR-012: Late Resolution of Previously Unresolved Operations

### Status

Accepted

### Context

Automatic reconciliation may exhaust its configured limits without establishing whether an attempt succeeded or failed.

An authoritative result may become available later.

### Decision

`UNRESOLVED` represents exhaustion of automatic reconciliation, not permanent inability to resolve an Operation.

Runtime may process a later authoritative status update correlated with the original OperationId and AttemptId.

The Runtime verifies the reported execution result and expected outcome before updating lifecycle state.

The Runtime preserves earlier `UNKNOWN` and `UNRESOLVED` history.

Late resolution produces an operational warning and activates the late-resolution cooldown.

Resolving the Operation does not automatically release independent restrictions.

### Rationale

Late resolution incorporates authoritative evidence without compromising retry safety or historical traceability.

### Consequences

- `UNRESOLVED` is not permanently terminal.
- Late results must be correlated to the original Operation and Attempt.
- Expected outcome must be verified before declaring success.
- Historical events remain available.
- Late resolution generates a warning and cooldown.
- Independent restrictions remain effective until their own release conditions are satisfied.

---

## ADR-013: Environment-Independent Runtime Action Intent

### Status

Accepted

### Context

The Runtime must support environment-specific action domains without requiring generic Runtime components to know every concrete action type.

A common `std::variant` would require the Runtime contract to enumerate all environment-specific action types.

Using `std::any` would provide a less explicit contract.

### Decision

Use a common ActionIntent containing opaque environment-specific action and expected-outcome payloads.

Conceptually:

```cpp
class ActionPayload {
public:
    virtual ~ActionPayload() = default;
};

class ExpectedOutcome {
public:
    virtual ~ExpectedOutcome() = default;
};

using ActionPayloadPtr =
    std::shared_ptr<const ActionPayload>;

using ExpectedOutcomePtr =
    std::shared_ptr<const ExpectedOutcome>;

struct ActionIntent {
    ActionPayloadPtr action;
    ExpectedOutcomePtr expected_outcome;
};
```

The concrete environment payloads derive from the abstract base classes.

The payloads are immutable after submission and use shared ownership through const-qualified pointers.

### Rationale

This provides a stable common request contract while allowing environment-specific action domains.

### Consequences

- Runtime treats concrete payloads as opaque.
- Environment capabilities interpret the payloads.
- Common ActionIntent contains no Runtime-owned identity or authority fields.
- V1 uses one configured environment integration.
- Multiple environment routing is deferred.

---

## ADR-014: Composite Environment Integration

### Status

Accepted

### Context

Environment-specific validation, execution, and outcome verification have different responsibilities and should not be combined into one environment component.

### Decision

Environment Integration consists of three separate capabilities:

1. Environment Validator.
2. Environment Execution Port.
3. Environment Verifier.

Action Executor remains a Runtime-side execution coordinator.

The three capabilities are configured as one composite integration during Runtime initialization.

V1 requires one compatible integration.

### Rationale

Separate capabilities preserve clear responsibility boundaries while allowing the Runtime to use a stable environment-independent orchestration contract.

### Consequences

- Action Executor is not replaced by the Environment Execution Port.
- Validator does not authorize execution.
- Execution Port does not control lifecycle or recovery.
- Verifier does not control lifecycle or recovery.
- Capability incompatibility is an initialization/configuration defect.
- Dynamic plugins and multiple environment routing are deferred.

---

## ADR-015: Warehouse Simulator as the V1 Environment

### Status

Accepted

### Context

The initial environment must demonstrate action validation, mutable preconditions, execution, expected-outcome verification, 
and controlled execution faults without external dependencies.

### Decision

Use the Warehouse Simulator as the concrete V1 environment.

The simulator models:

- Registered SKUs.
- Registered warehouse locations.
- Inventory quantities associated with SKU-location pairs.
- Fixed location capacity.

The action vocabulary is:

- `INSPECT_INVENTORY`
- `RECEIVE_STOCK`
- `PICK_STOCK`
- `TRANSFER_STOCK`

Inventory quantities are non-negative integers.

### Rationale

The warehouse domain provides concrete state changes and preconditions while remaining deterministic and bounded.

### Consequences

- Runtime remains environment-independent at the orchestration level.
- Warehouse action semantics remain inside environment-specific capabilities.
- The simulator is not the definition of the Runtime.
- Real warehouse APIs and external services are outside V1.

---

## ADR-016: Request Validation, Restrictions, Admission, and Operation Creation Order

### Status

Accepted

### Context

The Runtime must reject invalid requests before execution while ensuring that temporary restrictions are evaluated before Admission Control.

A registered Operation should represent a request that has passed the pre-registration gates.

### Decision

The request flow is:

1. Common envelope checks.
2. Environment-specific request validation.
3. Restriction assessment.
4. Blocking restriction produces HOLD without invoking Admission Control.
5. Admission Control.
6. Runtime validates and enforces the admission result.
7. Mutable environment precondition checking.
8. Operation creation and registration.
9. Attempt creation.
10. Pre-execution event barrier.
11. Runtime execution authorization.
12. Action Executor and Environment Execution Port.
13. Outcome verification and Runtime resolution.

Requests rejected or held before Operation registration do not create a registered Operation.

### Rationale

This prevents invalid or temporarily unsafe requests from creating unnecessary Operation records and preserves the distinction between request 
validity and execution eligibility.

### Consequences

- Request-level rejection and HOLD are not Operation lifecycle transitions.
- Mutable preconditions are checked after admission.
- Operation identity is assigned only after the pre-registration gates pass.
- Runtime Controller retains final authority.

---

## ADR-017: Operation Owns Immutable Request and Attempts

### Status

Accepted

### Context

The Runtime needs to retain the original request for verification, recovery, and reconciliation.

A separate OperationId-to-ActionIntent map would duplicate authoritative Operation data.

### Decision

Operation owns the following data:

- OperationId.
- Lifecycle state.
- Execution attempt records.
- Immutable original ActionIntent.
- Immutable ValidatedAction.
- Immutable ValidatedExpectedOutcome.

The validated representations shall correspond to the original
ActionIntent and shall be produced by the Environment Validator.

Operation retains the validated representations for execution,
verification, recovery, and reconciliation.

Operation Registry remains the sole owner of registered
Operation objects.

OperationFactory constructs an Operation using its
Runtime-assigned OperationId, original ActionIntent, and
validated representations.

The Runtime shall not create separate authoritative maps
for OperationId-to-ActionIntent or
OperationId-to-validated-request data.

### Rationale

This keeps the logical request, lifecycle, and attempt history together under one ownership boundary.

### Consequences

- Operation owns the original request and its validated
  representations.
- Operation owns its execution attempts.
- No duplicate authoritative request or validated-request
  store is introduced.
- Action Executor does not maintain a competing authoritative
  attempt store.
- OperationRegistry ownership remains unchanged.
- Runtime Controller retains lifecycle and execution authority.

---

## ADR-018: Pre-Execution Event Append Barrier and Failure Disposition

### Status

Accepted

### Context

Required pre-execution events must be recorded before execution authorization.

If the event append fails after Operation registration, the Runtime must not execute the action or leave a registered Operation indefinitely unresolved.

### Decision

The required pre-execution append is a barrier.

If the append fails:

- No execution authorization is issued.
- Environment Execution Port is not invoked.
- Attempt remains `NOT_STARTED`.
- Operation enters terminal lifecycle state `FAILED`.
- Operation failure reason identifies the pre-execution append failure.
- The result is not classified as confirmed executor failure.

The Runtime shall not bypass the shared Event Logger and Event Append Cooldown Controller gateway to record the failure through a direct append path.

### Rationale

This preserves the invariant that required event append success precedes execution authorization, without falsely claiming that the executor ran.

### Consequences

- Pre-execution append failure is an Operation processing failure.
- ExecutionStatus remains `NOT_STARTED`.
- Operation lifecycle may be `FAILED` while the attempt has not started.
- The Runtime returns a structured processing failure.
- If the gateway itself is unavailable, the Runtime cannot claim that a failure event was successfully appended.

---

## ADR-019: Execution Status and Outcome Verification Are Separate

### Status

Accepted

### Context

An executor may confirm that an action executed successfully while the expected postcondition is not observed.

Treating this as an execution failure would erase the distinction between execution and outcome correctness.

### Decision

Use separate ExecutionStatus and VerificationStatus.

ExecutionStatus retains:

- `NOT_STARTED`
- `PENDING`
- `SUCCEEDED`
- `FAILED`
- `UNKNOWN`

VerificationStatus uses:

- `MATCH`
- `MISMATCH`
- `UNABLE_TO_VERIFY`
- `NOT_APPLICABLE`
- `ERROR`

A verification mismatch does not rewrite a confirmed `SUCCEEDED` execution status.

### Verification Result Disposition

The Runtime shall interpret verification results as follows:

- MATCH:
  The expected outcome is verified. The Operation may enter
  COMPLETED.

- MISMATCH:
  The evidence contradicts the expected outcome. The Runtime
  shall preserve the confirmed execution status and evaluate
  recovery through Recovery Policy.

- UNABLE_TO_VERIFY:
  The available evidence is insufficient to determine whether
  the expected outcome was achieved. The Runtime shall enter
  RECONCILING when additional attempt status or evidence
  resolution is required.

- NOT_APPLICABLE:
  Outcome verification is not required for the execution result,
  such as a confirmed execution failure.

- ERROR:
  The verifier encountered an internal or evaluation error.
  The Runtime shall preserve the execution status and record
  the verification error separately.

Neither UNABLE_TO_VERIFY nor ERROR shall be treated as a
confirmed execution failure.

The Runtime shall not retry the action merely because
verification returned UNABLE_TO_VERIFY or ERROR.

Verification and evidence resolution shall remain bounded by
the existing reconciliation limits.

If the expected outcome remains unverified after the permitted
reconciliation process is exhausted, the Operation shall enter
UNRESOLVED and the unresolved-operation hold shall remain active.

A later authoritative result or additional evidence may allow
the Runtime to resume verification.

The Runtime shall not change ExecutionStatus::SUCCEEDED to
ExecutionStatus::FAILED solely because verification mismatched,
was unable to verify, or encountered an error.

### Rationale

This preserves accurate execution evidence and allows Recovery Policy to assess whether another attempt is safe.

### Consequences

- Executor success is not sufficient to declare Operation completion.
- Expected outcome must be verified.
- Verification mismatch requires recovery evaluation.
- Unknown evidence is not treated as confirmed execution failure.

---

## ADR-020: Atomic Warehouse Stock Transfer and Controlled Fault Injection

### Status

Accepted

### Context

A stock transfer modifies two inventory locations.

A partially applied transfer would introduce inconsistent simulator state and complicate Runtime reliability evaluation.

### Decision

`TRANSFER_STOCK` is atomic within the Warehouse Simulator.

Either:

- Source inventory is decremented and destination inventory is incremented; or
- Neither inventory change occurs.

Fault injection may simulate an unknown outcome after the atomic state change.

Fault injection does not change Runtime authority or allow the Runtime to assume whether the side effect occurred.

### Rationale

Atomic simulator operations provide a coherent environment state while still allowing the Runtime to exercise unknown-outcome reconciliation.

### Consequences

- Normal transfer execution cannot leave a partial inventory update.
- Unknown outcome may still require reconciliation.
- The Runtime must rely on execution evidence and status queries.
- Simulator fault injection remains deterministic and controlled.

---

## ADR-021: Two-Phase Environment Validation and Environment-Neutral Policy Context

### Status

Accepted

### Context

Some request properties are immutable and can be validated before admission.

Other preconditions depend on mutable environment state and should be checked only after restrictions and admission have passed.

Generic Admission Control must not depend on concrete Warehouse Simulator types.

### Decision

Environment Validator provides:

1. `validateRequest()` for structural, schema, action-domain, and expected-outcome compatibility checks.
2. `checkPreconditions()` for mutable environment-state checks after admission.

Request validation produces a narrow environment-neutral policy context projection, such as a stable `ActionTypeId`.

The projection shall not expose concrete simulator payloads or simulator-specific enums to generic Runtime policy interfaces.

### Rationale

This separates request validity from current execution eligibility and prevents generic Runtime policy components from becoming coupled to the V1 environment.

### Consequences

- Request validation occurs before restriction assessment.
- Mutable preconditions occur after Admission Control.
- A failed precondition does not create a registered Operation.
- Environment-specific action types remain within the Environment Integration.
- The existing Action Validator is reused; no duplicate validator component is introduced.

---

## Decision Review

These decisions define the initial implementation boundary.

Any proposed change that affects execution authority, Operation identity, retry safety, lifecycle transitions, event append ordering, 
environment contracts, or recovery behavior must be reviewed against the requirements and architecture documents before implementation.

The design shall be frozen only after the reconciled documents have been reviewed for consistency and the user confirms that the Linux repository 
documents have been updated.
