# Demonstration Tests

## 1. Purpose and scope

This document records the manual demonstrations performed against the Reliable Agent Runtime and Recovery Engine V1 application.

It captures the commands and interactions exercised, representative observed outputs, resulting behaviour, and the engineering property demonstrated by each test.

These are manual application-level demonstrations. They complement, but do not replace, the automated behavioral and integration tests.

The demonstrations use the Warehouse Simulator configured for V1.

## 2. Manual demonstration results

### 2.1 Successful inventory inspection

**Input**

```text
inspect SKU-1 LOCATION-A 5
```

**Observed result**

- Runtime submission returned `PRE_EXECUTION_EVENT_PENDING`.
- Admission reasons included `ALL_POLICIES_PASSED` and `ACTION_TYPE_ALLOWLIST_MATCH`.
- After runtime advancement, execution was confirmed successful.
- Verification returned `MATCH`.
- Operation status showed `COMPLETED`, with one successful attempt.

Representative status:

```text
Operation ID : operation-1
Lifecycle    : COMPLETED
Attempts     : 1

Attempt ID   : attempt-1
Execution    : SUCCEEDED
Verification : MATCH
```

**What it demonstrates**

A submitted inspection action passes through Runtime admission, execution, and postcondition verification before reaching successful completion.
The CLI reports the resulting operation state.

### 2.2 Inspection with an incorrect expected quantity

**Input**

An inspection was submitted with an expected inventory quantity that did not match the simulator's actual state.

**Observed result**

- Execution succeeded, but verification returned `MISMATCH`.
- The action was confirmed to have no effect.
- The Runtime permitted safe retry evaluation.
- Three attempts were performed.
- Each attempt executed successfully but produced a verification mismatch.
- The operation ultimately reached `FAILED` after the configured attempt budget was exhausted.

Representative final state:

```text
Operation ID : operation-2
Lifecycle    : FAILED
Attempts     : 3
```

The attempt history showed repeated `SUCCEEDED` execution results with `MISMATCH` verification results.

**What it demonstrates**

Execution success and verification success are separate outcomes. A confirmed no-effect inspection can be considered for bounded retry evaluation,
but retries remain subject to Runtime policy and attempt limits.

### 2.3 Successful stock reception

**Input**

```text
receive SKU-1 LOCATION-A 2 7
```

**Observed result**

- The Runtime accepted the action for processing.
- Execution was confirmed successful.
- The effect disposition was `EFFECT_CONFIRMED`.
- Verification returned `MATCH`.
- The operation completed successfully.
- Inventory at `LOCATION-A` increased from 5 to 7.

Representative inventory result:

```text
SKU       : SKU-1
Location  : LOCATION-A
Quantity  : 7
Occupancy : 7
Capacity  : 10
```

**What it demonstrates**

A state-changing action can produce a confirmed environment effect and a matching postcondition.
The simulator's resulting inventory is consistent with the verified action.

### 2.4 Stock reception with an incorrect expected quantity

**Input**

A stock-reception action was submitted with an expected postcondition inconsistent with the actual result.

**Observed result**

- The state-changing action produced a confirmed effect.
- Verification did not match the caller's expected outcome.
- A retry was rejected with `RECOVERY_NOT_PERMITTED`.
- The operation failed without repeating the confirmed mutation.

**What it demonstrates**

A verification mismatch does not automatically justify retrying an action. When the effect is confirmed, repeating a state-changing operation
could duplicate the mutation. The Runtime's recovery decision prevents that unsafe retry.

### 2.5 Successful stock picking

**Input**

```text
pick SKU-1 LOCATION-A 3 7
```

**Observed result**

The operation initially remained in `READY` while its pre-execution event barrier was pending. The inventory remained unchanged at that point.

After explicit advancement:

```text
Execution outcome : CONFIRMED_SUCCESS
Effect disposition : EFFECT_CONFIRMED
Verification outcome : MATCH
```

The resulting inventory was:

```text
SKU       : SKU-1
Location  : LOCATION-A
Quantity  : 7
Occupancy : 7
Capacity  : 10
```

The operation status showed `COMPLETED` with one attempt.

**What it demonstrates**

The Runtime does not execute an admitted action before the pre-execution event barrier is confirmed.
Once execution proceeds, the stock reduction is verified against the expected postcondition.

### 2.6 Successful stock transfer

**Input**

```text
transfer SKU-1 LOCATION-A LOCATION-B 4 3 4
```

**Observed result**

The transfer was admitted and initially remained pending at the pre-execution barrier. After advancement, execution and verification completed successfully.

| Location | Before | After |
|---|---:|---:|
| LOCATION-A | 7 | 3 |
| LOCATION-B | 0 | 4 |
| **Total** | **7** | **7** |

The operation completed with one attempt, confirmed execution effect, and matching verification.

**What it demonstrates**

A single transfer operation changes two inventory locations and verifies both expected postconditions.
The observed result preserves the total inventory quantity across the two locations.

### 2.7 Operation status inspection

**Input**

```text
status operation-1
```

**Observed result**

The CLI displayed the operation identifier, lifecycle state, attempt count, and attempt history, including execution and verification outcomes.

Representative output:

```text
Operation ID : operation-1
Lifecycle    : COMPLETED
Attempts     : 1

Attempt History

Attempt number : 1
Attempt ID     : attempt-1
Execution      : SUCCEEDED
Verification   : MATCH
```

**What it demonstrates**

The application exposes a structured operation snapshot without requiring access to Runtime internals.
The status view makes lifecycle and attempt-level results inspectable.

### 2.8 Live Event Log Viewer

**Input**

```text
events
```

Then select:

```text
1. Live Logs
```

**Observed result**

The viewer displayed event records with sequence, timestamp, domain, source, and event type.

During the initial inspection, some execution records appeared as `UNKNOWN`. This was traced to missing presentation-layer handling
for `OPERATION_ATTEMPT_DISPOSITION`, not to missing event payload data.

The formatter was subsequently corrected. The event type then appeared by its proper name.

**What it demonstrates**

The application provides a live snapshot of stored Runtime events. The initial output also exposed a presentation defect,
which was corrected and verified rather than being treated as a successful result prematurely.

### 2.9 Historical Event Records and filtering

**Input**

From the Event Log Viewer, select:

```text
2. Historical Records
```

The historical interface provides filtering by:

- Event domain
- Event source
- Event type
- Start timestamp
- End timestamp

It also provides an option to clear all filters.

**Observed result**

After the event-type presentation and selection handling were corrected, the historical viewer displayed the `OPERATION_ATTEMPT_DISPOSITION` event.

A subsequent unfiltered historical refresh showed the stored records, including:

```text
DOMAIN     : EXECUTION
EVENT TYPE : OPERATION_ATTEMPT_DISPOSITION
```

The viewer also displayed active filter values and the total number of returned records.

An earlier attempt using a timestamp range of `10` to `20` returned no records. This was expected because the stored timestamps were much larger
epoch-millisecond values. The initial zero-result restriction filter likewise did not establish a filtering defect.

**What it demonstrates**

The historical viewer retrieves stored event records and supports query filters. The successful re-test confirms that operation-attempt disposition
events can be presented and retrieved through the historical event interface.

### 2.10 Event type filtering — operation-attempt disposition

**Test**

The event-type presentation and historical selection handling were checked after the initial `UNKNOWN` output was identified.

**Observed result**

The viewer's event-type options included:

```text
OPERATION_ATTEMPT_DISPOSITION
```

The missing selection-handler case was added. A subsequent viewer run displayed the event under its correct name, and the historical records
included the corresponding execution-domain record.

**What it demonstrates**

The event type is represented consistently across payload formatting, event-type formatting, menu selection, and historical retrieval.
This test covers the presentation and selection path; it does not establish that every possible event type or filter combination was manually exercised.

### 2.11 CLI input validation

**Test inputs**

```text
help
inventory
inventory SKU-UNKNOWN LOCATION-A
inventory SKU-1 LOCATION-UNKNOWN
inspect SKU-1 LOCATION-A
receive SKU-1 LOCATION-A -1 5
pick SKU-1 LOCATION-A 2 invalid
transfer SKU-1 LOCATION-A LOCATION-B abc 3 4
status
advance extra
this-is-not-a-command
inventory SKU-1 LOCATION-A
```

**Observed result**

The CLI correctly reported:

- Usage errors for missing or extra arguments.
- Unknown SKU and unknown location errors.
- Numeric validation errors for negative or nonnumeric input.
- An unknown-command response for an unsupported command.

The final inventory query still reported:

```text
SKU      : SKU-1
Location : LOCATION-A
Quantity : 5
```

All 12 checks in this test batch passed.

**What it demonstrates**

Malformed commands and invalid numeric arguments are rejected at the CLI boundary. The application remains usable after errors,
and the tested invalid inputs did not cause unintended inventory mutation.

### 2.12 Command history

**Test**

The command history was exercised using the Up and Down arrow keys.

The checks included:

- Recalling previous commands.
- Navigating between recent commands.
- Returning to the current or unfinished input.
- Excluding empty commands from history.
- Exercising the bounded history limit with more than ten commands.

**Observed result**

The user confirmed that the command-history tests worked as expected. The implementation retains the most recent ten non-empty commands in memory.

**What it demonstrates**

The interactive CLI supports bounded in-memory command history and Up/Down navigation, including restoration of unfinished input.
This is application-session history, not persistent shell history.

### 2.13 Terminal interruption and EOF

**Test**

- Ctrl+C while entering a command.
- Ctrl+D at an empty prompt in a separate application run.
- Continued interaction after terminal input handling.
- Terminal use after leaving the Event Log Viewer.

**Observed result**

- Ctrl+C cleared the current input and left the application running.
- Repeated `^C` characters appeared in the terminal output. This was retained as a minor cosmetic observation; it did not prevent continued use.
- Ctrl+D at an empty prompt exited cleanly.
- The terminal remained usable after the Event Log Viewer returned control to the host CLI.

**What it demonstrates**

The CLI handles input cancellation and EOF without leaving the application or terminal unusable.
The Ctrl+C display behaviour is a known cosmetic limitation and is not presented as polished interrupt handling.

### 2.14 Application startup and shutdown

**Test**

The application was launched normally, initialized, and exited through the CLI.

**Observed result**

The startup presentation appeared, followed by successful initialization messages for the application, Runtime Controller, and Warehouse environment.

The CLI accepted commands and exited through `quit` with:

```text
Leaving Reliable Agent Runtime CLI.
```

Normal startup and quit behaviour were tested.

**What it demonstrates**

The application composition and initialization path operate successfully, and the interactive application supports orderly termination.

### 2.15 Help and license startup arguments

**Test**

The following startup arguments were exercised:

```text
./build/runtime-app --help
./build/runtime-app --license
```

**Observed result**

Both argument paths were tested. The help and license presentation paths were exercised.

**Observed result**

Both argument paths completed successfully.

- `--help` displayed the application usage information.
- `--license` displayed `MIT License`.
- The SPDX identifier was `MIT`.
- The license status was `License adopted`.
- The output directed users to the root `LICENSE` file for the complete terms.

**What it demonstrates**

The application handles its documented startup arguments and correctly
reports the project's adopted MIT License.
**What it demonstrates**

The application handles its documented startup arguments. License selection remains a separate release decision.

## 3. Consolidated Warehouse demonstration results

The six-operation Warehouse demonstration produced the following final summary:

| Operation | Scenario | Final lifecycle | Attempts |
|---|---|---|---:|
| operation-1 | Successful inspection | COMPLETED | 1 |
| operation-2 | Inspection mismatch and bounded retries | FAILED | 3 |
| operation-3 | Successful stock receipt | COMPLETED | 1 |
| operation-4 | Unsafe retry after confirmed effect | FAILED | 1 |
| operation-5 | Successful stock pick | COMPLETED | 1 |
| operation-6 | Successful stock transfer | COMPLETED | 1 |
| **Total** | **6 operations** | **4 completed, 2 failed** | **8** |

The two failed operations demonstrate different failure mechanisms:

- `operation-2` exhausted its attempt budget after repeated verification mismatches on a confirmed no-effect inspection.
- `operation-4` was not retried because the state-changing effect had already been confirmed.

The distinction is important: retry eligibility depends on the known effect disposition and Runtime recovery policy, not merely on whether verification matched.

## 4. Automated verification evidence

The following results were recorded separately from the manual demonstrations:

| Verification | Result |
|---|---|
| Clean CMake build | Passed |
| Behavioral tests | 45 passed, 0 failed |
| CTest | 1/1 passed |
| `git diff --check` | No reported issues |

These automated results are supporting verification evidence. They are not represented as manually executed demonstrations in this document.

## 5. Scope and interpretation

The demonstrations establish observed behaviour for the tested V1 application workflows and interactions.

They do not establish that every possible Runtime state, recovery path, event type, filter combination, or environment failure has been manually exercised.

The automated behavioral test suite provides additional coverage beyond these demonstrations. In particular, the manual Warehouse
demonstrations should not be interpreted as proof that every execution-uncertainty or reconciliation failure path was exercised through the ordinary simulator.

## 6. Summary

The manual demonstrations exercised the principal V1 application workflows: inspection, stock receipt, stock picking, stock transfer,
operation status inspection, event viewing, CLI validation, command history, terminal handling, and application startup and shutdown.

The observed results show the application interacting with the Runtime through its intended command interface while preserving the Runtime's authority
over admission, execution, verification, and recovery decisions.
