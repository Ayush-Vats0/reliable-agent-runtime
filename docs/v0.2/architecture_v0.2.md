# System Architecture
## Reliable Agent Runtime and Recovery Engine

**Version:** 0.2 — Frozen Design Baseline
**Language:** C++17

## 1. Architectural Overview

The system separates Agent decision-making from execution reliability.

The Runtime Controller is the central orchestration component between the Agent and the execution layer.

Version 1 uses a deterministic Warehouse Simulator as its first Environment Integration. 
The Warehouse Simulator is an adapter used to demonstrate the Runtime contracts; it does not define the Runtime's architecture.

The Runtime is environment-independent at the orchestration level. This means that the Runtime uses stable contracts and opaque environment-specific payloads. 
It does not mean that Version 1 supports arbitrary production environments or dynamic environment routing.

## 2. Architectural Components

### 2.1 Agent

Responsibilities:

- Select actions.
- Specify expected outcomes.
- Submit an ActionIntent.
- Receive structured operation results.
- Make subsequent decisions based on reported results.

Restrictions:

- Cannot directly invoke the Action Executor.
- Cannot modify Runtime lifecycle state.
- Cannot independently activate or release execution restrictions.
- Cannot supply Runtime-owned OperationId, AttemptId, attempt number, lifecycle state, execution status, or execution authorization.

### 2.2 Runtime Controller

Responsibilities:

- Accept and coordinate action requests.
- Coordinate common and environment-specific validation.
- Assess execution restrictions.
- Coordinate Admission Control.
- Assign operation and attempt identities.
- Create and register Operations after admission and precondition gates pass.
- Coordinate the pre-execution event barrier.
- Issue execution authorization.
- Coordinate execution and outcome verification.
- Maintain operation lifecycle state.
- Coordinate recovery, reconciliation, and late resolution.
- Activate and release execution restrictions.
- Report authoritative operation results to the Agent.

The Runtime Controller is the sole authority for operation lifecycle management, execution authorization, and execution restriction management.

### 2.3 ActionIntent

The common request envelope contains:

- An environment-specific action payload.
- An expected-outcome specification.

The common model uses abstract payload contracts:

- `ActionPayload`
- `ExpectedOutcome`

The concrete Warehouse Simulator payloads derive from these contracts.

The Runtime treats the concrete payloads as opaque except where an environment capability is explicitly responsible for interpreting them.

The payloads are immutable after submission and use shared ownership through const-qualified pointers.

The common ActionIntent contains no Runtime-owned identity or authority fields.

### 2.4 Environment Integration

Version 1 configures one Environment Integration at Runtime initialization.

The integration consists of three separate capabilities:

1. Environment Validator.
2. Environment Execution Port.
3. Environment Verifier.

The conceptual bundle is:

```cpp
struct EnvironmentIntegration {
    std::shared_ptr<const EnvironmentValidator> validator;
    std::shared_ptr<EnvironmentExecutionPort> execution_port;
    std::shared_ptr<const EnvironmentVerifier> verifier;
};
```

This is a conceptual architecture shape. Exact interfaces and header definitions will be finalized during core-type and interface implementation.

The three capabilities must agree on the supported action payloads, validated representations, and evidence types.

A missing or incompatible required capability is an initialization/configuration defect, not an ordinary Agent request rejection.

Version 1 does not implement dynamic plugin loading or multiple environment routing.

### 2.5 Environment Validator

The existing Action Validator is reused as the Environment Validator. A duplicate validator component shall not be introduced.

The validator provides two distinct operations.

#### Request validation

`validateRequest()` checks:

- Supported action type.
- Payload structure and parameters.
- Required fields and identifier validity.
- Expected-outcome structure.
- Compatibility between action and expected outcome.
- Environment-specific request validity.
- Environment-specific action permissions or capability constraints.

It produces:

- An opaque validated action.
- An opaque validated expected outcome.
- A narrow, environment-neutral policy context projection.

The policy context may include a stable `ActionTypeId`. It shall not expose concrete Warehouse Simulator payloads or simulator-specific enums to 
generic Admission Control.

Request validation does not authorize execution.

#### Mutable precondition checking

`checkPreconditions()` checks current environment state, such as:

- Sufficient source inventory for a pick.
- Sufficient source inventory for a transfer.
- Destination capacity.
- Other mutable conditions required by the action.

This check occurs after restrictions and Admission Control have passed, but before Operation registration and execution authorization.

A failed mutable precondition returns a structured request-processing result and does not create a registered Operation.

### 2.6 Admission Control

Admission Control returns a PolicyEvaluationResult with one of the
existing PolicyOutcome values:

- PASS
- REJECT
- HOLD
- ERROR

Runtime Controller validates and enforces the result.

PASS maps to the Runtime admission decision ACCEPT.
REJECT and HOLD map to their corresponding admission decisions.
ERROR represents an admission evaluation error and is not a normal
admission decision.

A blocking active restriction produces HOLD before Admission Control
is invoked.

REJECT, HOLD, and ERROR do not create a registered Operation.

### 2.7 Restriction Registry

The Runtime Controller owns the Restriction Registry.

The Registry:

- Owns restriction records.
- Maintains current restriction status.
- Validates its own restriction modification commands.
- Assesses all active restrictions.
- Returns a consolidated assessment with a `blocks_execution` result for each applicable restriction.
- Processes deterministic expiration according to the existing design.

The Runtime Controller authorizes evidence-dependent restriction changes and enforces the resulting execution decision.

No other component may directly modify restriction records.

### 2.8 Operation and Operation Registry

An Operation represents one logical Agent action request that has passed the pre-registration gates.

Operation owns:

- OperationId.
- Lifecycle state.
- Execution attempt records.
- Immutable original ActionIntent.
- Immutable ValidatedAction.
- Immutable ValidatedExpectedOutcome.

The validated representations are retained for execution, verification,
recovery, and reconciliation.

They are owned by Operation and are not stored in a separate
authoritative OperationId-to-validated-request map.

The Operation owns its attempts.

The Operation Registry remains the sole owner of registered Operation objects.

The Runtime shall not create a separate authoritative OperationId-to-ActionIntent map.

OperationFactory constructs an Operation using:

- Runtime-assigned OperationId.
- Immutable original ActionIntent.
- Immutable ValidatedAction.
- Immutable ValidatedExpectedOutcome.

The validated representations must correspond to the original
ActionIntent and the result of the Environment Validator.

OperationFactory shall not independently validate or authorize
the action. It constructs the Operation from representations
already produced and accepted by the Runtime request-processing
flow.

The exact construction and registration APIs will be finalized
during implementation.

The exact construction and registration APIs will be finalized during implementation.

### 2.9 ExecutionAttempt

An ExecutionAttempt represents one executor invocation associated with a logical Operation.

It retains:

- AttemptId.
- OperationId.
- Attempt number.
- ExecutionStatus.

Attempt numbers start at 1 and increment for each authorized retry.

A retry retains the original OperationId and receives a new AttemptId.

Attempt records remain associated with their owning Operation.

### 2.10 Action Executor

The Action Executor remains a Runtime-side execution coordinator.

Responsibilities:

- Receive a Runtime-authorized execution request.
- Coordinate the execution attempt.
- Invoke the Environment Execution Port.
- Return execution status and evidence.
- Support querying an existing attempt.
- Prevent duplicate execution of the same AttemptId.

The Action Executor does not:

- Own the Operation Registry.
- Create a competing authoritative attempt store.
- Change Operation lifecycle state.
- Activate or release Runtime restrictions.
- Authorize retries independently.

A repeated execute request for an existing AttemptId must return or query the existing attempt record rather than blindly repeat the side effect.

### 2.11 Environment Execution Port

The Environment Execution Port is the environment-specific execution capability.

Responsibilities:

- Interpret the validated environment action.
- Interact with the configured environment.
- Apply the action to environment state.
- Return execution status and evidence.
- Support querying the status of an existing attempt.

The port does not own Runtime lifecycle authority, operation identity assignment, admission, recovery, or restriction management.

The Warehouse Simulator's Environment Execution Port shall maintain
an in-memory execution receipt/ledger keyed by AttemptId.

The ledger records the simulator-side execution disposition and
available evidence needed to answer a status query and prevent
duplicate side effects for the same AttemptId.

This ledger is not the authoritative Runtime Operation or lifecycle
store. Operation remains the authoritative Runtime-owned record of
attempt status and history.

The simulator-side ledger is in-memory and does not provide
deduplication guarantees across process restarts.

### 2.12 Environment Verifier

The Environment Verifier is an environment-specific outcome evaluator.

It receives:

- Validated expected outcome.
- Execution result evidence.

It returns a verification result independent of execution status.

It does not:

- Authorize execution.
- Change lifecycle state.
- Determine retry eligibility.
- Activate or release restrictions.
- Coordinate recovery.

### 2.13 Recovery Policy

Responsibilities:

- Evaluate failure classifications.
- Determine retry eligibility.
- Enforce retry limits.
- Determine when reconciliation is required.
- Reject unsafe recovery attempts.

The Recovery Policy recommends or determines recovery eligibility according to its contract. Runtime Controller retains final execution authorization.

### 2.14 Event Logger and Event Append Cooldown Controller

The Event Logger maintains centralized append-only event history.

The Event Append Cooldown Controller participates in the shared append gateway.

All event appends must pass through this gateway.

The gateway:

- Enforces append cooldown rules.
- Validates append requests through the component-owned validation boundary.
- Returns structured append results.
- Prevents direct append bypasses.

The gateway is shared by all Runtime components that need to append events.

The Runtime must not authorize execution if a required pre-execution append fails.

If the gateway is unavailable or rejects an append, the Runtime shall not claim that the required event was successfully recorded.

### 2.15 Clock

The Clock provides the time source required for:

- Restriction creation and expiration.
- Cooldown calculation.
- Reconciliation deadlines.
- Bounded operation processing.

Components shall use the configured Clock abstraction rather than independently relying on uncontrolled wall-clock calls.

### 2.16 Warehouse Simulator

The Warehouse Simulator is the concrete V1 environment.

It models:

- Registered SKUs.
- Registered warehouse locations.
- Inventory quantities associated with SKU-location pairs.
- Fixed location capacity.

Inventory quantity is a non-negative integer.

The simulator supports:

- `INSPECT_INVENTORY`
- `RECEIVE_STOCK`
- `PICK_STOCK`
- `TRANSFER_STOCK`

The simulator is deterministic under normal execution and supports controlled fault injection at the execution boundary.

A stock transfer is atomic: source and destination inventory updates either both occur or neither occurs.

The simulator does not define Runtime lifecycle or execution authority.

## 3. Communication and Data Boundaries

The Agent communicates exclusively through the Runtime Controller.

The Runtime Controller coordinates:

- Environment Validator.
- Restriction Registry.
- Admission Control.
- OperationFactory.
- Operation Registry.
- Action Executor.
- Recovery Policy.
- Event append gateway.
- Environment Verifier.

The Action Executor invokes the Environment Execution Port.

The Environment Verifier evaluates execution evidence against the validated expected outcome.

The Runtime Controller receives the component results and determines the corresponding lifecycle transitions and restriction changes.

## 4. Request Processing and Execution Sequence

The V1 request flow is:

1. Agent submits ActionIntent.
2. Runtime performs common envelope checks.
3. Environment Validator performs request validation.
4. Validator returns validated action, validated expected outcome, and policy context.
5. Runtime assesses all active restrictions.
6. If any restriction blocks execution, return `HOLD`; do not invoke Admission Control.
7. Admission Control evaluates the policy context.
8. Runtime validates and enforces the admission result.
9. If admission is not `ACCEPT`, return the result without creating a registered Operation.
10. Environment Validator checks mutable preconditions.
11. If preconditions fail, return a structured result without creating a registered Operation.
12. Runtime assigns OperationId.
13. OperationFactory constructs an Operation containing immutable ActionIntent.
14. OperationRegistry registers the Operation.
15. Runtime creates and associates an ExecutionAttempt with status `NOT_STARTED`.
16. Runtime appends required pre-execution events through the shared gateway.
17. If the required append fails, no execution authorization is issued; the attempt remains `NOT_STARTED`; 
    the Operation enters `FAILED` with a pre-execution failure reason.
18. If the append succeeds, Runtime Controller issues execution authorization.
19. Operation lifecycle enters `EXECUTING`.
20. Action Executor invokes the Environment Execution Port.
21. Executor returns status and evidence.
22. Runtime coordinates status updates and verification.
23. Runtime Controller determines completion, failure, recovery, reconciliation, or unresolved disposition.
24. Runtime reports the structured result to the Agent.

The exact internal method signatures and result structures will be finalized during implementation.

## 5. Execution Authority

Only the Runtime Controller may:

- Change Operation lifecycle state.
- Issue execution authorization.
- Authorize a retry.
- Activate or release execution restrictions.
- Coordinate reconciliation.
- Determine authoritative operation disposition.
- Communicate authoritative operation status to the Agent.

The Agent may request actions but cannot bypass Runtime controls.

ValidatedAction is not an execution authorization token.

ExecutionAuthorization is Runtime-issued and bound to the applicable Operation, Attempt, attempt number, and validated action.

Its construction and issuance shall be restricted to Runtime-controlled code.

## 6. Operation and Attempt Identity

Each logical Operation has a unique OperationId.

Each execution attempt has a unique AttemptId and incrementing attempt number.

Identifiers are used to:

- Associate execution requests with results.
- Query the status of a specific attempt.
- Prevent duplicate execution of the same attempt.
- Correlate retries with the original logical Operation.
- Reconstruct operation and attempt history from events.

A retry retains the original OperationId but receives a new AttemptId.

Reconciliation targets the exact uncertain attempt.

## 7. Execution and Verification Results

The Runtime distinguishes:

- Confirmed execution success.
- Confirmed execution failure.
- Pending execution.
- Unknown execution outcome.

Outcome verification is a separate dimension.

Verification statuses are:

- `MATCH`
- `MISMATCH`
- `UNABLE_TO_VERIFY`
- `NOT_APPLICABLE`
- `ERROR`

`OUTCOME_MISMATCH` is not an ExecutionStatus.

A confirmed execution success may still produce a verification mismatch.

The Runtime shall not rewrite `SUCCEEDED` to `FAILED` merely because the expected outcome did not match.

A verification mismatch requires Recovery Policy evaluation before another attempt is considered.

## 8. Failure and Recovery Architecture

An unknown outcome must not automatically be classified as failure.

The Runtime shall query the original attempt when reconciliation is supported.

A new execution attempt must not occur until the original attempt's outcome and retry safety have been evaluated.

A retry is authorized only when:

- The original attempt is sufficiently resolved.
- Recovery Policy permits another attempt.
- Retry limits permit another attempt.
- Runtime Controller issues new execution authorization.

The new attempt uses a new AttemptId and incremented attempt number.

## 9. Execution Holds and Independent Restrictions

When an operation becomes unresolved, Runtime Controller activates the associated unresolved-operation hold.

While that hold blocks execution:

- New requests receive `HOLD`.
- Requests are not executed or queued.
- Admission Control is not invoked for requests blocked by that restriction.
- The Agent cannot bypass the hold.

The Runtime tracks restrictions independently, including:

- Unresolved-operation hold.
- Executor-health hold.
- Active cooldown restriction.
- Other applicable Runtime policy restrictions.

Resolving one restriction does not automatically release another.

Only Runtime Controller may activate or release restrictions.

## 10. Cooldown Policy

Version 1 uses deterministic cooldown values:

| Trigger | Cooldown |
|---|---:|
| Late operation resolution | 30 seconds |
| Repeated executor failures or simulated health problems | 60 seconds |

These are prototype parameters, not production-validated thresholds.

Cooldown expiration makes a new request eligible for Admission Control. It does not guarantee acceptance or authorize execution.

A future monitoring scanner may recommend dynamic cooldown durations. Actual infrastructure monitoring and dynamic scanner-generated recommendations are outside V1.

## 11. Late Operation Resolution

An Operation marked `UNRESOLVED` may receive an authoritative status update later.

The Runtime shall:

- Correlate the update with the original OperationId and AttemptId.
- Verify the reported execution result.
- Verify the expected outcome.
- Update lifecycle state when appropriate.
- Preserve the earlier `UNKNOWN` and `UNRESOLVED` history.
- Record an operational warning.
- Apply the late-resolution cooldown.

Resolving an Operation does not automatically release independent executor-health holds or other restrictions.

## 12. Pre-Execution Event Barrier Failure

The pre-execution event barrier occurs after Operation registration and attempt creation but before execution authorization.

If a required append fails:

- The Environment Execution Port is not invoked.
- No ExecutionAuthorization is issued.
- The attempt remains `NOT_STARTED`.
- The Operation lifecycle becomes `FAILED`.
- The Operation failure reason identifies the append failure.
- ExecutionStatus remains `NOT_STARTED`.
- The failure is not classified as confirmed executor failure.

The Runtime returns a structured processing failure to the Agent.

The Runtime shall not bypass the shared append gateway to record the failure through a direct append path.

If the gateway itself is unavailable, the Runtime cannot claim that a failure event was successfully appended.

## 13. Architectural Constraints

AC-01: The Agent cannot directly access the Action Executor.

AC-02: Only the Runtime Controller controls Operation lifecycle transitions.

AC-03: Invalid actions cannot reach the Environment Execution Port.

AC-04: Unknown outcomes cannot be treated as confirmed failures.

AC-05: Unresolved operations cannot be blindly resubmitted.

AC-06: Recovery attempts must be bounded.

AC-07: Execution holds must prevent unsafe subsequent operations.

AC-08: Logging failures must not falsely indicate execution success.

AC-09: Every new Agent request must pass through Admission Control unless a blocking restriction causes an earlier HOLD.

AC-10: A HOLD decision must not execute or queue the request.

AC-11: Independent execution restrictions must be tracked and released separately.

AC-12: Cooldown expiration must not bypass Admission Control.

AC-13: Late operation resolution must preserve operation and attempt history.

AC-14: Late resolution must not automatically release independent restrictions.

AC-15: Request rejection or HOLD before Operation registration must not create a registered Operation.

AC-16: Operation shall own its immutable ActionIntent and attempt records.

AC-17: The Environment Integration shall consist of separate Validator, Execution Port, and Verifier capabilities.

AC-18: Runtime policy interfaces shall not depend on concrete Warehouse Simulator payload types.

AC-19: Execution authorization shall be issued only by Runtime Controller.

AC-20: Required pre-execution event append failure shall prevent execution authorization and environment invocation.

AC-21: Pre-execution append failure shall not be represented as confirmed executor failure.

AC-22: ExecutionStatus and VerificationStatus shall remain separate.

AC-23: Warehouse stock transfer shall be atomic within the simulator.

## 14. Initial Implementation Boundary

The initial implementation will be:

- Single-process.
- Sequential.
- Synchronous.
- C++17 based.
- Deterministic under normal simulator execution.
- In-memory for Operation records.
- Independent of external LLM services.
- Integrated with one configured Warehouse Simulator.

Concurrency, distributed execution, persistent storage, dynamic environment routing, and production-grade external execution guarantees are outside V1.

## 15. Future Extensibility

The architecture shall permit a future environment adapter to implement the stable validation, execution, and 
verification contracts without requiring the Runtime Controller to be redesigned.

This does not require V1 to implement dynamic plugins, multiple environments, or arbitrary production adapters.
