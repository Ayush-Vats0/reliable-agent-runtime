# System Architecture
## Reliable Agent Runtime and Recovery Engine

**Version:** 0.1

## 1. Architectural Overview

The system follows a modular architecture that separates agent
decision-making from execution reliability.

The Runtime Controller acts as the central orchestration component
between the Agent and the execution layer.

The system uses a simulated environment for deterministic execution
and controlled failure testing.

## 2. Architectural Components

### 2.1 Agent

Responsibilities:
- Generate action requests.
- Specify expected outcomes.
- Receive execution results.
- Make subsequent decisions based on reported results.

Restrictions:
- Cannot directly invoke the Action Executor.
- Cannot modify runtime lifecycle state.
- Cannot independently release execution holds.

### 2.2 Runtime Controller

Responsibilities:
- Accept and coordinate execution requests.
- Manage operation identifiers.
- Coordinate validation and execution.
- Maintain execution lifecycle state.
- Coordinate outcome verification.
- Enforce execution holds.
- Coordinate recovery and reconciliation.
- Report execution status to the Agent.

The Runtime Controller is the sole authority for execution
lifecycle management.

### 2.3 Admission Control

Admission Control evaluates every new Agent action request before execution.

It returns one of three decisions:

- ACCEPT: The request is valid and execution conditions permit processing.
- REJECT: The request is invalid, unauthorized, or violates an execution policy.
- HOLD: The request may be valid, but execution is temporarily restricted.

The Runtime Controller enforces the admission decision.

**V1 Scope Note — Admission HOLD**

The `HOLD` admission decision is retained in the architecture as a reserved capability for future extensibility. 
No currently defined V1 admission policy is expected to produce an admission-specific `HOLD`.

In V1, restriction-based `HOLD` is handled by the Restriction Registry and enforced by the Runtime Controller. 
Admission Control is not responsible for duplicating restriction-based holds.

Future versions may introduce admission-specific temporary conditions, such as pending external authorization or review, if required by the target environment. 
Such conditions must be explicitly defined, including their resolution and re-evaluation behaviour, before implementation.

This decision preserves the architectural extension point without introducing an undefined HOLD workflow into V1.

### 2.4 Cooldown and Health Control

This responsibility manages:
- Cooldown restrictions.
- Executor-health restrictions.
- Simulated health conditions.
- Earliest permitted resumption time.

Cooldown expiration does not automatically authorize execution.
The Runtime Controller must reevaluate all active restrictions.

### 2.5 Action Validator

Responsibilities:
- Validate action types and parameters.
- Check execution permissions.
- Check environmental preconditions.
- Reject invalid requests before execution.

### 2.6 Action Executor

Responsibilities:
- Execute validated actions.
- Interact with the simulated environment.
- Return execution results.
- Support status queries for previously submitted operations.

The executor does not independently modify runtime lifecycle state.

### 2.7 Recovery Policy

Responsibilities:
- Evaluate failure classifications.
- Determine retry eligibility.
- Enforce retry limits.
- Determine when status reconciliation is required.
- Reject unsafe recovery attempts.

### 2.8 Event Logger

Responsibilities:
- Record operation identifiers.
- Record lifecycle transitions.
- Record execution results.
- Record failures and recovery decisions.
- Record execution holds and releases.

Logging is observational and must not misrepresent execution outcomes.

### 2.9 Simulated Environment

Responsibilities:
- Represent the environment in which actions execute.
- Maintain environmental state.
- Produce deterministic execution outcomes.
- Support controlled fault injection.

The environment is accessed through the Action Executor.

## 3. Communication Boundaries

The Agent communicates exclusively through the Runtime Controller.

The Runtime Controller coordinates:
- Action Validator
- Action Executor
- Recovery Policy
- Event Logger

The Action Executor interacts with the Simulated Environment.

The Runtime Controller receives execution information and determines
the corresponding lifecycle transitions.

## 4. Execution Authority

Only the Runtime Controller may:
- Change runtime lifecycle state.
- Place execution on hold.
- Release execution holds.
- Authorize subsequent operations.
- Communicate authoritative execution status to the Agent.

The Agent may request actions but cannot bypass runtime controls.

## 5. Operation and Attempt Identification

Each logical operation shall have a unique `operation_id`.

Each execution attempt belonging to that operation shall have a
distinct `attempt_id` and an incrementing attempt number.

The identifiers shall be used to:
- Associate execution requests with results.
- Query the status of a specific execution attempt.
- Prevent duplicate submission of the same attempt.
- Correlate retries with the original logical operation.
- Reconstruct operation and attempt history from execution events.

A retry retains the original `operation_id` but receives a new `attempt_id`.

## 6. Failure and Recovery Architecture

The runtime distinguishes:
- Confirmed success.
- Confirmed execution failure.
- Outcome mismatch.
- Pending execution.
- Unknown execution outcome.

An unknown outcome must not automatically be classified as failure.

The runtime shall query the status of the original operation when
reconciliation is supported.

A new execution attempt must not occur until the original operation's
outcome and retry safety have been evaluated.

## 7. Execution Hold

When an operation's outcome becomes UNKNOWN, the Runtime Controller shall activate the execution hold.

The hold shall remain active until reconciliation establishes a safe condition for continued execution.

While the hold is active:
- Unsafe subsequent actions are rejected.
- The Agent cannot bypass the hold.
- The Runtime Controller coordinates reconciliation.
- The hold is released only after the required conditions are satisfied.

## 8. Admission and Execution Restrictions

Every new Agent action request passes through admission control.

The Runtime evaluates the request and determines whether it should be accepted, rejected, or held.

Execution restrictions are independently tracked.

These include:
- Unresolved-operation hold.
- Executor-health hold.
- Active cooldown restriction.
- Other applicable runtime policy restrictions.

Resolving one restriction does not automatically release another.

Only the Runtime Controller can release execution restrictions.

## 9. Cooldown Policy

Version 1 uses deterministic cooldown values:

| Trigger | Cooldown |
|---|---:|
| Late operation resolution | 30 seconds |
| Repeated executor failures or simulated health problems | 60 seconds |

These are prototype parameters, not production-validated thresholds.

Cooldown expiration makes a new request eligible for admission evaluation. It does not guarantee acceptance.

A future monitoring scanner may recommend dynamic cooldown durations. The Runtime Controller will retain final authority over execution admission.

## 10. Late Operation Resolution

An operation marked UNRESOLVED may receive an authoritative status update later.

The Runtime shall:
- Correlate the update with the original operation and attempt identifiers.
- Verify the expected outcome.
- Update the operation lifecycle when appropriate.
- Preserve the earlier UNKNOWN and UNRESOLVED history.
- Record a late-resolution warning.
- Apply the applicable cooldown policy.

Resolving an operation does not automatically release independent health restrictions.

## 11. Architectural Constraints

AC-01: The Agent cannot directly access the executor.

AC-02: Only the Runtime Controller controls lifecycle transitions.

AC-03: Invalid actions cannot reach the executor.

AC-04: Unknown outcomes cannot be treated as confirmed failures.

AC-05: Unresolved operations cannot be blindly resubmitted.

AC-06: Recovery attempts must be bounded.

AC-07: Execution holds must prevent unsafe subsequent operations.

AC-08: Logging failures must not falsely indicate execution success.

AC-09: Every new Agent request must pass through admission control.

AC-10: A HOLD decision must not execute or queue the request.

AC-11: Independent execution restrictions must be tracked and released separately.

AC-12: Cooldown expiration must not bypass admission evaluation.

AC-13: Late operation resolution must preserve operation and attempt history.

AC-14: Late resolution must not automatically release independent restrictions.

## 12. Initial Implementation Boundary

The initial implementation will be:
- Single-process.
- Synchronous.
- C++17 based.
- Deterministic.
- Independent of external LLM services.

Concurrency, distributed execution, and persistent storage are
outside the initial implementation scope.

## 13. Future Extensibility

The architecture should permit replacement of the simulated Agent
and Environment interfaces without requiring the entire Runtime
Controller to be redesigned.

