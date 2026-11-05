# Runtime State Machine

## 1. Purpose

This document defines the lifecycle of an action handled by the Reliable Agent Runtime.

The state machine establishes:

- Which lifecycle transitions are permitted.
- Which component has authority to initiate transitions.
- How execution outcomes are represented.
- How ambiguous outcomes are reconciled.
- When execution holds are applied and released.
- How bounded recovery is performed.

The Runtime Controller is the sole authority responsible for changing the lifecycle state of an operation.

## 2. Separation of State Concepts

The implementation distinguishes three concepts.

### 2.1 Runtime Lifecycle State

Lifecycle state describes what the Runtime Controller is currently doing with an operation.

The initial lifecycle states are:

| State | Meaning |
|---|---|
| `IDLE` | No active operation is being processed. |
| `VALIDATING` | The requested action is being validated. |
| `READY` | The action has passed validation and is eligible for execution. |
| `EXECUTING` | The executor is attempting to perform the action. |
| `VERIFYING` | The runtime is checking the execution result against the expected outcome. |
| `RECONCILING` | The runtime is querying the status of an existing operation whose outcome is uncertain. |
| `RECOVERING` | The recovery policy is evaluating or preparing a permitted recovery attempt. |
| `COMPLETED` | The operation has achieved its expected outcome. |
| `FAILED` | The operation has a confirmed failure and no permitted recovery remains. |
| `UNRESOLVED` | The runtime cannot establish the final outcome within the configured reconciliation limits. |

`COMPLETED` and `FAILED` are terminal operation states.

`UNRESOLVED` indicates that automatic reconciliation has exhausted its configured limits without establishing the outcome. 
It is not permanently terminal. A later authoritative status update may resolve the operation.

### 2.2 Operation Execution Status

Execution status describes what is known about the executor's handling of an operation.

| Status | Meaning |
|---|---|
| `NOT_STARTED` | Execution has not begun. |
| `PENDING` | The executor has accepted the operation, but its outcome is not yet final. |
| `SUCCEEDED` | Execution completion has been confirmed. |
| `FAILED` | Execution failure has been confirmed. |
| `UNKNOWN` | The operation may have executed, but its outcome cannot currently be confirmed. |

`PENDING` and `UNKNOWN` are deliberately different:

- `PENDING` means execution is known to be ongoing or awaiting completion.
- `UNKNOWN` means the runtime lacks sufficient evidence to determine whether execution occurred or completed.

Neither status independently authorizes a retry.

### 2.3 Execution Hold

An execution hold is a runtime-controlled safety restriction.

For the initial implementation, an unresolved operation places the runtime under hold. While an unresolved-operation hold is active, 
new Agent action requests receive a HOLD admission decision. The Runtime does not execute or queue these requests. 
The Agent may resubmit after the restriction is cleared, subject to a fresh admission evaluation.

The hold is not a lifecycle state or an execution status. Execution restrictions are maintained as independently identifiable runtime controls managed 
exclusively by the Runtime Controller. The Runtime evaluates all applicable active restrictions during admission control.

### 2.4 Admission Decision

Every new Agent action request is evaluated by Runtime admission control.

The possible decisions are:

| Decision | Meaning |
|---|---|
| `ACCEPT` | The request is valid and execution conditions permit processing. |
| `REJECT` | The request is invalid, unauthorized, or violates an execution policy. |
| `HOLD` | Do not execute or queue the request; return a structured response explaining that admission is temporarily restricted. |

The Agent may resubmit later, but every submission must undergo admission evaluation again.

In Version 1, a HOLD decision does not place the request in a queue. 
The Runtime returns a structured admission response containing the applicable restriction and, where available, the earliest eligible resubmission time. 
Any subsequent submission is evaluated as a new admission request.

An admission decision is separate from operation lifecycle state and execution status.

### 2.5 Execution Restrictions

The Runtime tracks independently identifiable restrictions:

- Unresolved-operation hold.
- Executor-health hold.
- Active cooldown restriction.
- Other applicable runtime policy restrictions.

Resolving one restriction does not automatically release another.

When an unresolved operation is authoritatively resolved, its associated unresolved-operation hold may be released. 
Independent executor-health holds, cooldown restrictions, and other policy restrictions remain active until their respective release conditions are satisfied.

Only the Runtime Controller may activate or release these restrictions.

## 3. Permitted Lifecycle Transitions

The following transitions define the normal execution path and its failure-handling branches.

| Current State | Next State | Condition |
|---|---|---|
| `IDLE` | `VALIDATING` | A new action request is received. |
| `VALIDATING` | `READY` | Validation succeeds. |
| `VALIDATING` | `FAILED` | Validation fails. |
| `READY` | `EXECUTING` | Runtime authorizes execution. |
| `EXECUTING` | `VERIFYING` | Executor returns a result requiring outcome verification. |
| `EXECUTING` | `RECONCILING` | The execution outcome becomes uncertain. |
| `VERIFYING` | `COMPLETED` | The observed outcome matches the expected outcome. |
| `VERIFYING` | `RECOVERING` | A confirmed failure or outcome mismatch requires recovery evaluation. |
| `VERIFYING` | `FAILED` | The outcome is confirmed unsuccessful and recovery is not permitted. |
| `RECONCILING` | `COMPLETED` | The original operation is confirmed successful and the expected outcome is verified. |
| `RECONCILING` | `RECOVERING` | The original operation is confirmed failed and recovery evaluation is appropriate. |
| `RECONCILING` | `UNRESOLVED` | Reconciliation limits are exhausted without establishing the outcome. |
| `RECOVERING` | `READY` | Recovery policy permits another safe execution attempt. |
| `RECOVERING` | `FAILED` | Recovery is prohibited or retry limits are exhausted. |
| `UNRESOLVED` | `VERIFYING` | An authoritative late execution result is received and requires postcondition verification. |
| `VERIFYING` | `COMPLETED` | The late result confirms success and the expected outcome is verified. |
| `VERIFYING` | `FAILED` | The late result confirms failure and no permitted recovery remains. |
| `VERIFYING` | `RECOVERING` | The late result confirms failure and recovery evaluation is appropriate. |

The runtime must reject any transition that is not explicitly permitted by the state machine.

## 4. Normal Execution Flow

The normal successful path is:

`IDLE → VALIDATING → READY → EXECUTING → VERIFYING → COMPLETED`

The Runtime Controller coordinates every transition.

The Agent:

1. Proposes an action.
2. Supplies the expected outcome.
3. Receives the structured operation result.
4. Uses that result to determine its next decision.

The Agent cannot directly change lifecycle state or invoke the executor.

## 5. Failure and Recovery Flow

When an execution attempt fails, the runtime must distinguish confirmed failure from an uncertain outcome.

### 5.1 Confirmed Failure

When the executor confirms that an operation failed:

1. The runtime enters `RECOVERING`.
2. The Recovery Policy evaluates whether another attempt is safe.
3. The policy checks retry eligibility and the configured attempt limit.
4. If recovery is permitted, the runtime returns to `READY`.
5. Otherwise, the operation enters `FAILED`.

A retry must not be authorized merely because an execution request returned an error.

#### 5.1.1 Verification Mismatch

A verification mismatch occurs when the executor reports successful execution, but the expected postcondition is not observed.

This must be distinguished from a confirmed executor failure.

The Runtime shall:

1. Record the executor's reported success.
2. Record the failed postcondition verification.
3. Classify the outcome as a verification mismatch.
4. Consult the Recovery Policy before considering another attempt.

The Runtime must not automatically repeat an action merely because its expected postcondition was not observed.

A retry is permitted only when the Recovery Policy establishes that another attempt is safe.

If the effect of the original attempt cannot be established sufficiently to make a safe decision, the Runtime must not retry blindly.

### 5.2 Unknown Outcome

When the executor response is lost, times out, or otherwise cannot establish the final result:

1. The operation status becomes `UNKNOWN`.
2. The Runtime Controller activates the execution hold.
3. The lifecycle enters `RECONCILING`.
4. The runtime queries the status of the specific uncertain attempt using its operation ID and attempt ID.
5. The runtime does not submit a new operation merely because the response is missing.

Possible reconciliation results:

- Confirmed success: verify the expected outcome and complete the operation.
- Confirmed failure: evaluate recovery eligibility.
- Still pending or unknown: continue reconciliation within configured limits.
- Reconciliation limit exhausted: enter `UNRESOLVED` and retain the execution hold.

## 6. Operation Identity and Retry Safety

Every logical operation receives a unique operation ID.

The operation ID is used to:

- Correlate execution requests and responses.
- Query the status of an existing operation.
- Detect duplicate submissions.
- Associate retries and recovery decisions with the original logical operation.
- Reconstruct operation history from event records.

A retry is a new execution attempt associated with the same logical operation. It must not be confused with blindly submitting a new operation.

The executor must support status lookup using both operation ID and attempt ID and retain sufficient attempt status 
information for the lifetime of the prototype's operation records.

The initial implementation will use in-memory operation records. Persistent storage is outside the current scope.

### 6.1 Logical Operation and Execution Attempt

A logical operation represents the Agent's original action request.

An execution attempt represents one invocation of the executor for that logical operation.

Each logical operation has:
- One unique `operation_id`.
- One or more execution attempts.
- A distinct `attempt_id` for every execution attempt.
- An incrementing attempt number for tracking retry order.

A retry retains the original `operation_id` but receives a new `attempt_id`.

Reconciliation must query the specific uncertain attempt, not blindly initiate another attempt.

Duplicate detection must distinguish a repeated submission of the same attempt from an explicitly authorized retry.

## 7. Execution Hold Rules

The following rules apply:

1. The Runtime Controller alone can activate or release an execution hold.
2. An unresolved operation activates the hold.
3. New agent action submissions are rejected while the hold is active.
4. A missing executor response does not authorize hold release.
5. The hold may be released only after the original operation has been reconciled and the runtime has established a safe condition for continued execution.
6. The Agent cannot independently release or bypass the hold.

Version 1 applies execution restrictions to the sequential runtime as a whole. The Runtime nevertheless tracks each restriction independently, 
so resolving one restriction does not release another.

## 8. Bounded Recovery and Reconciliation

Recovery and reconciliation must have explicit limits.

The implementation will define configurable limits for:

- Maximum execution attempts.
- Maximum reconciliation queries.
- Maximum operation processing duration.

When a limit is reached:

- Confirmed unsuccessful operations enter `FAILED`.
- Operations with an unresolved outcome enter `UNRESOLVED`.
- An unresolved operation retains its execution hold.

The runtime must not enter an infinite retry or reconciliation loop.

## 9. Cooldown Management

Version 1 uses deterministic cooldown values:

| Trigger | Cooldown |
|---|---:|
| Late operation resolution | 30 seconds |
| Repeated executor failures or simulated health problems | 60 seconds |

These are initial prototype parameters, not production-validated thresholds.

Cooldown expiration makes a new request eligible for admission evaluation. It does not automatically authorize execution.

The Runtime shall communicate applicable cooldown information to the Agent.

The Agent does not need access to internal health diagnostics or recovery-policy reasoning.

A future monitoring scanner may recommend dynamic cooldown durations. The Runtime Controller retains final authority over admission decisions.

## 10. Late Resolution of Unresolved Operations

An operation in `UNRESOLVED` may receive an authoritative status update after automatic reconciliation has exhausted its limits.

The Runtime shall:

1. Correlate the update with the original operation ID and attempt ID.
2. Verify the reported execution result.
3. Verify the expected outcome.
4. Update the operation lifecycle when the outcome is established.
5. Preserve the earlier UNKNOWN and UNRESOLVED history.
6. Record an operational warning.
7. Apply the late-resolution cooldown policy.

If success is confirmed and the expected outcome is verified, the operation enters `COMPLETED`.

Resolving the operation does not automatically release independent executor-health holds or other active restrictions.

## 11. State Machine Invariants

The following invariants must always hold:

- **SMI-01:** Only the Runtime Controller can change an operation's lifecycle state.
- **SMI-02:** Only validated actions can enter `READY`.
- **SMI-03:** Only the Runtime Controller can authorize execution.
- **SMI-04:** `PENDING` and `UNKNOWN` must never be treated as confirmed failure.
- **SMI-05:** An operation with an unknown outcome must not be blindly resubmitted.
- **SMI-06:** Every operation must have a unique operation ID.
- **SMI-07:** A retry must pass the recovery policy's safety checks.
- **SMI-08:** Execution holds cannot be released by the Agent.
- **SMI-09:** Recovery and reconciliation must be bounded.
- **SMI-10:** An operation cannot enter `COMPLETED` until its expected outcome has been verified.
- **SMI-11:** An unresolved operation must retain its execution hold.
- **SMI-12:** Terminal operation states cannot transition back into active lifecycle states. `UNRESOLVED` is not a terminal state and may transition to VERIFYING following an authoritative late status update.
- **SMI-13:** An executor-reported success with a failed postcondition verification must not automatically authorize another execution attempt.

## 12. Initial Implementation Constraints

The first implementation will use:

- C++17.
- A single-process runtime.
- A deterministic simulated environment.
- In-memory operation records.
- Explicit state transitions.
- Bounded execution and reconciliation attempts.
- Deterministic fault injection for testing.

Concurrency, distributed execution, persistent recovery across process restarts, and production-grade transaction guarantees are outside the current implementation scope.

These limitations must remain explicit in the project documentation.
