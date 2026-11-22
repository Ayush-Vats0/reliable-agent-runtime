# Runtime State Machine
## Reliable Agent Runtime and Recovery Engine

**Version:** 0.2 — Design Reconciliation Draft

## 1. Purpose

This document defines the lifecycle of an Operation handled by the Reliable Agent Runtime.

The state machine establishes:

- Which lifecycle transitions are permitted.
- Which component has authority to initiate transitions.
- How execution outcomes are represented.
- How verification results are represented.
- How ambiguous outcomes are reconciled.
- When execution restrictions are applied and released.
- How bounded recovery is performed.
- How pre-execution failures are represented.

The Runtime Controller is the sole authority responsible for changing the lifecycle state of an Operation.

## 2. Separation of State Concepts

The implementation distinguishes:

1. Runtime lifecycle state.
2. Execution status.
3. Verification status.
4. Admission decision.
5. Execution restrictions.

These concepts are related but are not interchangeable.

### 2.1 Runtime Lifecycle State

Lifecycle state describes the Runtime Controller's processing state for a registered Operation.

| State | Meaning |
|---|---|
| `IDLE` | The registered Operation has not entered Runtime processing. |
| `VALIDATING` | Runtime is checking the registered Operation and its associated data for consistency. |
| `READY` | The Operation has passed required checks and is eligible for execution authorization. |
| `EXECUTING` | The Runtime has authorized an attempt and the executor is performing it. |
| `VERIFYING` | The Runtime is evaluating execution evidence against the expected outcome. |
| `RECONCILING` | The Runtime is querying or resolving an existing attempt whose outcome is pending or uncertain. |
| `RECOVERING` | Recovery Policy is evaluating or preparing a permitted recovery attempt. |
| `COMPLETED` | The Operation has achieved its expected outcome. |
| `FAILED` | Operation processing has concluded unsuccessfully and no permitted recovery remains. |
| `UNRESOLVED` | Automatic reconciliation limits have been exhausted without establishing the final outcome. |

`COMPLETED` and `FAILED` are terminal Operation states.

`UNRESOLVED` represents exhaustion of automatic reconciliation. It is not permanently terminal. A later authoritative status update may resolve the Operation.

`FAILED` may represent a confirmed execution failure or a terminal processing failure before execution. 
The execution status and failure reason must distinguish these cases.

### 2.2 Operation Execution Status

Execution status describes what is known about the executor's handling of an attempt.

| Status | Meaning |
|---|---|
| `NOT_STARTED` | The executor has not begun the attempt. |
| `PENDING` | The executor has accepted the attempt, but its outcome is not final. |
| `SUCCEEDED` | Execution completion has been confirmed. |
| `FAILED` | Execution failure has been confirmed. |
| `UNKNOWN` | The attempt may have executed, but its outcome cannot currently be confirmed. |

`PENDING` and `UNKNOWN` are deliberately different:

- `PENDING` means execution is known to be ongoing or awaiting completion.
- `UNKNOWN` means the Runtime lacks sufficient evidence to determine whether execution occurred or completed.

Neither status independently authorizes a retry.

A pre-execution event append failure leaves the attempt at `NOT_STARTED`. It must not set the attempt's execution status to `FAILED`, 
because the executor was never invoked.

### 2.3 Verification Status

Verification status describes whether execution evidence satisfies the expected outcome.

| Status | Meaning |
|---|---|
| `MATCH` | The observed evidence satisfies the expected outcome. |
| `MISMATCH` | The evidence contradicts the expected outcome. |
| `UNABLE_TO_VERIFY` | The available evidence is insufficient to determine whether the expected outcome was achieved. |
| `NOT_APPLICABLE` | Outcome verification is not applicable to the execution result. |
| `ERROR` | The verifier encountered an internal or evaluation error. |

Verification status is separate from ExecutionStatus.

A confirmed execution success may produce `MISMATCH`.

A verification mismatch does not rewrite `SUCCEEDED` to `FAILED`.

A confirmed execution failure produces `NOT_APPLICABLE` for outcome verification.

### 2.4 Verification Result Handling

The Runtime shall handle verification results as follows:

| Verification Status | Runtime Disposition |
|---|---|
| `MATCH` | Operation may transition to `COMPLETED`. |
| `MISMATCH` | Operation transitions to `RECOVERING` when recovery evaluation is appropriate. |
| `UNABLE_TO_VERIFY` | Operation transitions to `RECONCILING` when additional evidence or attempt-status resolution is required. |
| `NOT_APPLICABLE` | No outcome verification is performed for the execution result. |
| `ERROR` | Verification processing error is recorded separately; execution status is preserved. |

`UNABLE_TO_VERIFY` and `ERROR` shall not cause the Runtime
to retry the action automatically.

The Runtime may continue bounded reconciliation of the existing
attempt to obtain authoritative status or additional evidence.

If the expected outcome remains unverified after reconciliation
limits are exhausted, the Operation shall transition to
`UNRESOLVED`.

The unresolved-operation hold shall remain active while the
Operation is `UNRESOLVED`.

A late authoritative result or additional evidence may return
the Operation to verification or recovery processing.

A verification result shall not rewrite a confirmed
`ExecutionStatus::SUCCEEDED` to `FAILED`.

### 2.5 Admission Decision

Every new Agent action request is evaluated through Runtime admission control unless an earlier blocking restriction causes a HOLD.

| Decision | Meaning |
|---|---|
| `ACCEPT` | The request is valid and execution conditions permit processing. |
| `REJECT` | The request is invalid, unauthorized, or violates an execution policy. |
| `HOLD` | The request may be valid, but execution is temporarily restricted. |

A HOLD request is not executed or queued.

A later submission is a new request and must undergo fresh admission evaluation.

Admission decisions are not Operation lifecycle states or execution statuses.

Admission Control internally returns a PolicyEvaluationResult.

The existing PolicyOutcome values are:
- PASS
- REJECT
- HOLD
- ERROR

PASS maps to the Runtime admission decision ACCEPT.

ERROR represents an admission evaluation failure. It is not a
normal admission decision and does not create a registered Operation.

### 2.6 Execution Restrictions

The Runtime tracks independently identifiable restrictions:

- Unresolved-operation hold.
- Executor-health hold.
- Active cooldown restriction.
- Other applicable Runtime policy restrictions.

Resolving one restriction does not automatically release another.

When an unresolved Operation is authoritatively resolved, its associated unresolved-operation hold may be released.

Independent executor-health holds, cooldown restrictions, and other policy restrictions remain active until their respective release conditions are satisfied.

Only the Runtime Controller may activate or release restrictions.

## 3. Request Processing Before Operation Registration

A request passes through the following pre-registration stages:

1. Common ActionIntent envelope checks.
2. Environment-specific request validation.
3. Restriction assessment.
4. Admission Control, if no blocking restriction exists.
5. Runtime validation and enforcement of the admission result.
6. Mutable environment precondition checking.

The following results do not create a registered Operation:

- Invalid common request envelope.
- Environment request validation rejection.
- Blocking restriction resulting in HOLD.
- Admission REJECT.
- Admission HOLD.
- Admission ERROR.
- Failed mutable environment precondition.

These are request-processing results, not Operation lifecycle transitions.

Only after the request has passed these gates does the Runtime assign an OperationId, construct an Operation, and register it.

## 4. Operation Initialization and Permitted Transitions

The registered Operation follows the lifecycle transitions below.

| Current State | Next State | Condition |
|---|---|---|
| `IDLE` | `VALIDATING` | Operation is registered and Runtime begins final consistency validation. |
| `VALIDATING` | `READY` | Operation, ActionIntent, validated representations, and attempt association are consistent. |
| `VALIDATING` | `FAILED` | Final Runtime consistency validation fails and no recovery is applicable. |
| `READY` | `EXECUTING` | Required pre-execution event append succeeds and Runtime issues execution authorization. |
| `READY` | `FAILED` | Required pre-execution event append fails. |
| `EXECUTING` | `VERIFYING` | Executor confirms success. Runtime enters VERIFYING to evaluate the expected outcome. |
| `EXECUTING` | `RECOVERING` | Executor confirms failure and recovery evaluation is appropriate. |
| `EXECUTING` | `RECONCILING` | Attempt is pending or its outcome becomes uncertain and requires status resolution. |
| `VERIFYING` | `COMPLETED` | Expected outcome is verified as MATCH. |
| `VERIFYING` | `RECOVERING` | Mismatch or another unsuccessful verification result requires recovery evaluation. |
| `VERIFYING` | `RECONCILING` | Verification returns `UNABLE_TO_VERIFY` or `ERROR`, and additional attempt-status or evidence resolution is required. |
| `VERIFYING` | `FAILED` | Verification processing is conclusively unsuccessful and no permitted recovery remains. |
| `RECONCILING` | `VERIFYING` | Existing attempt is confirmed successful and expected outcome requires verification. |
| `RECONCILING` | `RECOVERING` | Existing attempt is confirmed failed and recovery evaluation is appropriate. |
| `RECONCILING` | `RECONCILING` | Attempt remains pending or unknown and reconciliation continues within limits. |
| `RECONCILING` | `UNRESOLVED` | Reconciliation limits are exhausted without establishing the execution outcome or verifying the expected postcondition.
The unresolved-operation hold remains active. |
| `RECOVERING` | `READY` | Recovery Policy permits another safe attempt and Runtime prepares a new attempt. |
| `RECOVERING` | `FAILED` | Recovery is prohibited or retry limits are exhausted. |
| `UNRESOLVED` | `VERIFYING` | An authoritative late result confirms execution success and requires outcome verification. |
| `UNRESOLVED` | `RECOVERING` | An authoritative late result confirms execution failure and recovery evaluation is appropriate. |
| `VERIFYING` | `COMPLETED` | Late success is verified against the expected outcome. |
| `VERIFYING` | `RECOVERING` | Late result or verification establishes a recoverable unsuccessful outcome. |
| `VERIFYING` | `FAILED` | Late result or verification establishes an unsuccessful outcome and no recovery remains. |

The Runtime shall reject any transition that is not explicitly permitted.

When an Operation enters `UNRESOLVED` because the expected
postcondition cannot be verified, the Runtime shall preserve
the confirmed execution status and the verification result.

The Runtime shall not create a new execution attempt solely
to resolve `UNABLE_TO_VERIFY` or verifier `ERROR`.

A new execution attempt may be created only through the
existing recovery process after the original attempt's status
has been established and Recovery Policy determines that
another attempt is safe.

## 5. Normal Execution Flow

The normal successful path for a registered Operation is:

`IDLE → VALIDATING → READY → EXECUTING → VERIFYING → COMPLETED`

The request-processing and admission stages occur before Operation registration and are not represented as Operation lifecycle transitions.

The Runtime Controller coordinates every lifecycle transition.

The Agent:

1. Proposes an ActionIntent.
2. Supplies the expected outcome.
3. Receives the structured Operation result.
4. Uses that result to determine its next decision.

The Agent cannot directly change lifecycle state or invoke the executor.

## 6. Pre-Execution Event Barrier

The Runtime creates and registers the Operation after request validation, restriction assessment, admission, and mutable precondition checking.

The Runtime creates an ExecutionAttempt with status `NOT_STARTED`.

Before issuing execution authorization, the Runtime appends required pre-execution events through the shared Event Logger and Event Append Cooldown Controller gateway.

### 6.1 Append succeeds

If the required append succeeds:

1. Runtime Controller issues execution authorization.
2. Operation transitions from `READY` to `EXECUTING`.
3. Action Executor invokes the Environment Execution Port.

### 6.2 Append fails

If the required append fails:

1. No execution authorization is issued.
2. The Environment Execution Port is not invoked.
3. ExecutionAttempt remains `NOT_STARTED`.
4. Operation transitions from `READY` to `FAILED`.
5. The Operation failure reason identifies the pre-execution event append failure.
6. The failure is not classified as confirmed executor failure.
7. Runtime returns a structured processing failure to the Agent.

The Runtime shall not bypass the shared append gateway to record the failure through a direct append path.

If the gateway itself is unavailable, the Runtime cannot claim that a failure event was successfully recorded.

## 7. Confirmed Execution Failure

When the executor confirms that an attempt failed:

1. ExecutionStatus becomes `FAILED`.
2. Outcome verification is `NOT_APPLICABLE`.
3. The Runtime enters `RECOVERING`.
4. Recovery Policy evaluates whether another attempt is safe.
5. The policy checks retry eligibility and configured limits.
6. If recovery is permitted, Runtime prepares a new attempt and returns to `READY`.
7. Otherwise, the Operation enters `FAILED`.

A retry must not be authorized merely because an execution request returned an error.

## 8. Verification Mismatch

A verification mismatch occurs when the executor reports successful execution, but the expected postcondition is not observed.

The Runtime shall:

1. Preserve ExecutionStatus `SUCCEEDED`.
2. Record VerificationStatus `MISMATCH`.
3. Record the failed postcondition verification.
4. Consult Recovery Policy before considering another attempt.

The Runtime must not automatically repeat an action merely because its expected postcondition was not observed.

A retry is permitted only when Recovery Policy establishes that another attempt is safe.

If the effect of the original attempt cannot be established sufficiently to make a safe decision, the Runtime must not retry blindly.

## 9. Unknown Outcome

When the executor response is lost, times out, or otherwise cannot establish the final result:

1. ExecutionStatus becomes `UNKNOWN`.
2. Runtime Controller activates the unresolved-operation hold.
3. Operation lifecycle enters `RECONCILING`.
4. Runtime queries the status of the specific attempt using OperationId and AttemptId.
5. Runtime does not submit a new attempt merely because the response is missing.

Possible reconciliation results:

- Confirmed success: enter `VERIFYING` and verify the expected outcome.
- Confirmed failure: enter `RECOVERING`.
- Still pending: continue reconciliation within configured limits.
- Still unknown: continue reconciliation within configured limits.
- Reconciliation limit exhausted: enter `UNRESOLVED` and retain the unresolved-operation hold.

## 10. Operation Identity and Retry Safety

Every logical Operation receives a unique OperationId.

Every execution attempt receives a unique AttemptId and incrementing attempt number.

A retry:

- Retains the original OperationId.
- Receives a new AttemptId.
- Increments the attempt number.
- Preserves previous attempt records.
- Requires Recovery Policy approval.
- Requires Runtime Controller execution authorization.

The executor must support status lookup for the specific existing attempt.

A repeated execute request for the same AttemptId must not blindly repeat the side effect.

The initial implementation uses in-memory Operation records. Persistent storage is outside the current scope.

## 11. Execution Hold Rules

The following rules apply:

1. Runtime Controller alone can activate or release execution restrictions.
2. An unresolved Operation activates its associated unresolved-operation hold.
3. New Agent action submissions receive HOLD while a blocking restriction is active.
4. Held requests are neither executed nor queued.
5. A missing executor response does not authorize hold release.
6. The hold may be released only after the original Operation has been reconciled and a safe condition for continued execution has been established.
7. The Agent cannot independently release or bypass the hold.
8. Resolving one restriction does not release independent restrictions.

Version 1 applies restrictions to the sequential Runtime as a whole.

## 12. Bounded Recovery and Reconciliation

Recovery and reconciliation must have explicit limits.

The implementation shall define configurable limits for:

- Maximum execution attempts.
- Maximum reconciliation queries.
- Maximum operation processing duration.

When a limit is reached:

- Confirmed unsuccessful Operations enter `FAILED`.
- Operations with unresolved outcomes enter `UNRESOLVED`.
- An unresolved Operation retains its associated execution hold.

The Runtime must not enter an infinite retry or reconciliation loop.

## 13. Cooldown Management

Version 1 uses deterministic cooldown values:

| Trigger | Cooldown |
|---|---:|
| Late operation resolution | 30 seconds |
| Repeated executor failures or simulated health problems | 60 seconds |

These are initial prototype parameters, not production-validated thresholds.

Cooldown expiration makes a new request eligible for Admission Control. It does not automatically authorize execution.

The Runtime shall communicate applicable cooldown information to the Agent.

Internal health diagnostics and recovery-policy reasoning need not be exposed to the Agent.

## 14. Late Resolution of Unresolved Operations

An Operation in `UNRESOLVED` may receive an authoritative status update after automatic reconciliation has exhausted its limits.

The Runtime shall:

1. Correlate the update with the original OperationId and AttemptId.
2. Verify the reported execution result.
3. Verify the expected outcome.
4. Update the Operation lifecycle when the outcome is established.
5. Preserve the earlier `UNKNOWN` and `UNRESOLVED` history.
6. Record an operational warning.
7. Apply the late-resolution cooldown policy.

If success is confirmed and the expected outcome is verified, the Operation enters `COMPLETED`.

If failure is confirmed, the Runtime follows the applicable failure and recovery policy.

Resolving the Operation does not automatically release independent executor-health holds or other active restrictions.

## 15. Warehouse Simulator State and Preconditions

The Warehouse Simulator models:

- Registered SKUs.
- Registered locations.
- Inventory quantities for SKU-location pairs.
- Fixed location capacity.

Inventory quantities are non-negative integers.

Location capacity is the maximum total inventory quantity at that location, summed across all registered SKUs.

- RECEIVE_STOCK checks the location's total inventory after receiving stock.
- TRANSFER_STOCK checks the destination's total inventory after the transfer.
- Both actions require a positive quantity.
- A transfer's source and destination must be distinct.

The following action rules apply:

### INSPECT_INVENTORY

Reads the quantity of a registered SKU at a registered location.

The action does not mutate inventory.

### RECEIVE_STOCK

Increases the quantity of a registered SKU at a registered location.

The resulting quantity must not exceed the location's capacity.

### PICK_STOCK

Decreases inventory at a registered location.

The requested quantity must be positive and must not exceed available stock.

### TRANSFER_STOCK

Moves a positive quantity of a SKU from one registered location to another.

The source and destination must be distinct.

The source must have sufficient stock.

The destination must have sufficient capacity.

The source decrement and destination increment are atomic.

## 16. State Machine Invariants

The following invariants must always hold:

- **SMI-01:** Only the Runtime Controller can change an Operation's lifecycle state.
- **SMI-02:** Only validated and admitted requests can create registered Operations.
- **SMI-03:** Only the Runtime Controller can authorize execution.
- **SMI-04:** `PENDING` and `UNKNOWN` must never be treated as confirmed failure.
- **SMI-05:** An Operation with an unknown outcome must not be blindly resubmitted.
- **SMI-06:** Every Operation must have a unique OperationId.
- **SMI-07:** Every execution attempt must have a unique AttemptId.
- **SMI-08:** A retry must pass Recovery Policy safety checks.
- **SMI-09:** Execution restrictions cannot be released by the Agent.
- **SMI-10:** Recovery and reconciliation must be bounded.
- **SMI-11:** An Operation cannot enter `COMPLETED` until its expected outcome has been verified.
- **SMI-12:** An unresolved Operation must retain its associated unresolved-operation hold.
- **SMI-13:** `UNRESOLVED` is not permanently terminal and may transition following authoritative late evidence.
- **SMI-14:** An executor-reported success with failed postcondition verification must not automatically authorize another attempt.
- **SMI-15:** A pre-execution event append failure must not invoke the Environment Execution Port.
- **SMI-16:** A pre-execution append failure leaves the attempt `NOT_STARTED`.
- **SMI-17:** A pre-execution append failure is not a confirmed executor failure.
- **SMI-18:** A required event append must succeed before execution authorization is issued.
- **SMI-19:** ExecutionStatus and VerificationStatus must remain separate.
- **SMI-20:** A repeated execute request for the same AttemptId must not blindly repeat the side effect.
- **SMI-21:** A stock transfer must not leave a partially updated source/destination inventory state.

## 17. Initial Implementation Constraints

The first implementation will use:

- C++17.
- A single-process Runtime.
- Sequential operation processing.
- A deterministic Warehouse Simulator.
- In-memory Operation records.
- Explicit state transitions.
- Bounded execution and reconciliation attempts.
- Deterministic fault injection for final behavioral testing.

Concurrency, distributed execution, persistent recovery across process restarts, and production-grade transaction guarantees are outside the current 
implementation scope.

These limitations must remain explicit in the project documentation.
