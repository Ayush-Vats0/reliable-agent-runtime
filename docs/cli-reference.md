# Command-Line Interface Reference
## Reliable Agent Runtime and Recovery Engine

**Implementation:** V1
**Application:** `runtime-app`
**Environment:** Warehouse Simulator
**Interface:** Interactive terminal CLI

---

## 1. Overview

The V1 application provides an interactive Warehouse CLI for submitting actions to the Reliable Agent Runtime, inspecting warehouse inventory,
advancing pending runtime processing, examining operation status, and viewing recorded events.

The CLI is an application-layer component.

It interacts with the Runtime through `RuntimeApplicationInterface` and does not directly control the Runtime Controller or its internal services.

The CLI supports the following commands:

| Command | Purpose |
|---|---|
| `help` | Display available commands. |
| `inventory` | Inspect current warehouse inventory. |
| `inspect` | Submit an inventory inspection action. |
| `receive` | Submit a stock-receiving action. |
| `pick` | Submit a stock-picking action. |
| `transfer` | Submit a stock-transfer action. |
| `advance` | Advance pending runtime processing once. |
| `status` | Retrieve an operation snapshot. |
| `events` | Open the Event Log Viewer. |
| `quit` | Exit the application. |

## 2. Starting the Application

From the repository root:

```bash
./build/runtime-app
```

The application initializes its infrastructure, Admission Controller, Warehouse Environment Integration, Action Executor, Runtime Controller,
and application-facing interface.

A successful startup displays:

```text
Application initialization successful.
Runtime Controller is ready.
Warehouse environment is initialized.
```

The interactive prompt is:

```text
runtime>
```

### 2.1 Command-line options

The executable also supports:

```bash
./build/runtime-app --help
./build/runtime-app --license
```

The `--help` option displays application usage information.

The `--license` option displays the project's adopted MIT License,
its SPDX identifier (`MIT`), and the license status.

The complete license terms are provided in the root `LICENSE` file.

## 3. Warehouse Environment

The default V1 application fixture contains one SKU and two warehouse locations.

| Property | Configuration |
|---|---|
| SKU | `SKU-1` |
| Location A | `LOCATION-A` |
| Location B | `LOCATION-B` |
| Capacity at each location | 10 |
| Initial quantity at LOCATION-A | 5 |
| Initial quantity at LOCATION-B | 0 |

The Warehouse Simulator supports four action types:

- Inventory inspection.
- Stock receiving.
- Stock picking.
- Stock transfer.

The initial fixture is created during application initialization. Inventory changes made during an interactive session affect the in-memory simulator state.

## 4. General Command Syntax

Commands and their arguments are separated by whitespace.

For example:

```text
inspect SKU-1 LOCATION-A 5
```

The command parser tokenizes the input using whitespace separation.

The V1 CLI does not provide quoted multi-word arguments or an interactive command-line option parser.

Commands are case-sensitive and use the lowercase command names shown in this document.

A command with an incorrect number of arguments produces a usage error.

An unrecognized command produces an error message and displays a suggestion to use `help`.

## 5. Command Reference

### 5.1 help

**Syntax**

```text
help
```

Displays the available commands and their expected argument formats.

The command does not interact with the Runtime Controller.

Example:

```text
runtime> help
```

### 5.2 inventory

**Syntax**

```text
inventory <sku> <location>
```

Displays the current inventory quantity for a registered SKU at a registered location.

It also displays location occupancy and capacity when those values are available.

Example:

```text
runtime> inventory SKU-1 LOCATION-A
```

Example output:

```text
Warehouse Inventory
-------------------
SKU       : SKU-1
Location  : LOCATION-A
Quantity  : 5
Occupancy : 5
Capacity  : 10
```

**Behavior:**

- Checks whether the SKU exists.
- Checks whether the location exists.
- Retrieves the current inventory quantity.
- Retrieves location occupancy and capacity when available.

This is a read-only simulator query. It does not create an ActionIntent, Operation, or ExecutionAttempt.

Possible errors include:

```text
Unknown SKU: <sku>
```

```text
Unknown location: <location>
```

Inventory information may also be unavailable for a valid SKU-location combination.

### 5.3 inspect

**Syntax**

```text
inspect <sku> <location> <expected-qty>
```

Submits an inventory inspection action through RuntimeApplicationInterface.

The expected quantity is part of the expected-outcome specification used by the verification component.

Example:

```text
runtime> inspect SKU-1 LOCATION-A 5
```

The CLI constructs:

- `InspectInventoryAction`
- `InventoryQuantityExpectedOutcome`

Both are included in an `ActionIntent`.

The Runtime processes the request and returns an `ActionProcessingResult`.

The expected quantity is parsed as an unsigned integer. Invalid numeric input produces:

```text
Invalid expected quantity.
```

The command does not independently determine whether the submitted expected quantity is correct.
Outcome verification is performed by the Runtime using the configured environment verifier.

### 5.4 receive

**Syntax**

```text
receive <sku> <location> <quantity> <expected-qty>
```

Submits a stock-receiving action.

Arguments:

| Argument | Meaning |
|---|---|
| `sku` | SKU receiving additional stock. |
| `location` | Destination warehouse location. |
| `quantity` | Quantity to receive. |
| `expected-qty` | Expected resulting inventory quantity. |

Example:

```text
runtime> receive SKU-1 LOCATION-A 3 8
```

The CLI constructs:

- `ReceiveStockAction`
- `InventoryQuantityExpectedOutcome`

The Runtime and Warehouse Environment Integration perform validation and processing.

Both numeric arguments must be valid unsigned integers.

### 5.5 pick

**Syntax**

```text
pick <sku> <location> <quantity> <expected-qty>
```

Submits a stock-picking action.

Arguments:

| Argument | Meaning |
|---|---|
| `sku` | SKU from which stock is picked. |
| `location` | Source warehouse location. |
| `quantity` | Quantity to pick. |
| `expected-qty` | Expected resulting inventory quantity. |

Example:

```text
runtime> pick SKU-1 LOCATION-A 2 3
```

The CLI constructs:

- `PickStockAction`
- `InventoryQuantityExpectedOutcome`

The Warehouse Environment Validator and execution components determine whether the requested operation can be processed.

Both numeric arguments must be valid unsigned integers.

### 5.6 transfer

**Syntax**

```text
transfer <sku> <source> <destination> <quantity> <expected-source-qty> <expected-destination-qty>
```

Submits a stock-transfer action.

Arguments:

| Argument | Meaning |
|---|---|
| `sku` | SKU being transferred. |
| `source` | Source warehouse location. |
| `destination` | Destination warehouse location. |
| `quantity` | Quantity to transfer. |
| `expected-source-qty` | Expected inventory at the source after transfer. |
| `expected-destination-qty` | Expected inventory at the destination after transfer. |

Example:

```text
runtime> transfer SKU-1 LOCATION-A LOCATION-B 2 3 2
```

The CLI constructs:

- `TransferStockAction`
- `TransferExpectedOutcome`

The expected outcome specifies both source and destination quantities.

The Warehouse Simulator implements transfer as an atomic operation: the source and destination inventory updates either both occur or neither occurs.

All three numeric arguments must be valid unsigned integers.

### 5.7 Action Submission and Automatic Advancement

The `inspect`, `receive`, `pick`, and `transfer` commands share the same submission and result-presentation flow.

After submitting an ActionIntent, the CLI displays:

- Runtime submission status.
- OperationId, when present.
- Returned reason codes.

The CLI then checks the processing status.

It requests exactly one runtime advancement if the returned status is either:

- `OPERATION_ACCEPTED`
- `PRE_EXECUTION_EVENT_PENDING`

For other statuses, the CLI returns to the prompt without requesting advancement.

Example:

```text
Runtime submission result: PRE_EXECUTION_EVENT_PENDING
Operation ID: operation-1
Reason: ALL_POLICIES_PASSED
Reason: ACTION_TYPE_ALLOWLIST_MATCH
Reason: PRE_EXECUTION_EVENT_APPEND_NOT_CONFIRMED

One runtime advancement completed.
Execution results : 1
Verification results : 1
Reconciliation results : 0
```

This illustrates an important distinction: a request can be registered while its pre-execution event barrier remains pending.
The subsequent advancement allows the Runtime to process eligible pending work.

The CLI does not run an unlimited advancement loop. Further processing remains explicit through the `advance` command.

#### Execution details

When execution results are available, the CLI displays:

- OperationId.
- AttemptId.
- Execution outcome.
- Effect disposition.

Execution outcomes include:

| Value | Meaning |
|---|---|
| `CONFIRMED_SUCCESS` | Execution success was confirmed. |
| `CONFIRMED_FAILURE` | Execution failure was confirmed. |
| `PENDING` | Execution remains pending. |
| `UNKNOWN` | Execution outcome is unknown. |

Effect dispositions include:

| Value | Meaning |
|---|---|
| `NO_EFFECT_CONFIRMED` | No environment effect was confirmed. |
| `EFFECT_CONFIRMED` | An environment effect was confirmed. |
| `EFFECT_UNKNOWN` | The environment effect remains uncertain. |

#### Verification details

When verification results are available, the CLI displays:

- OperationId.
- AttemptId.
- Verification outcome.

Verification outcomes include:

| Value | Meaning |
|---|---|
| `MATCH` | Observed result matches the expected outcome. |
| `MISMATCH` | Observed result differs from the expected outcome. |
| `UNABLE_TO_VERIFY` | Verification could not establish the outcome. |
| `NOT_APPLICABLE` | Verification is not applicable. |
| `ERROR` | Verification encountered an error. |

Execution outcome and verification outcome are separate. A confirmed execution success does not automatically imply a verification match.

#### Reconciliation details

When reconciliation results are available, the CLI displays:

- OperationId.
- AttemptId.
- Reconciliation disposition.
- Whether a query was performed.
- Any returned execution outcome.
- Any returned effect disposition.

The displayed reconciliation dispositions include:

- `CONFIRMED_SUCCESS`
- `CONFIRMED_FAILURE`
- `PENDING`
- `UNKNOWN`
- `NO_RECORDED_RESULT`
- `QUERY_ERROR`
- `QUERY_LIMIT_EXHAUSTED`
- `PROCESSING_DURATION_EXHAUSTED`
- `INVALID_RESULT_IDENTITY`
- `INVALID_CONTEXT`
- `INVALID_EXECUTION_RESULT`
- `CONFIGURATION_ERROR`

A coordination failure, if present, is also displayed.

### 5.8 advance

**Syntax**

```text
advance
```

Requests one advancement of pending runtime processing.

Unlike action commands, this command does not submit a new ActionIntent.

Example:

```text
runtime> advance
```

The command displays a Runtime Advancement Report containing:

| Result field | Meaning |
|---|---|
| Pre-execution submissions | Number of pre-execution event submission results. |
| Execution results | Number of execution results. |
| Verification results | Number of verification results. |
| Reconciliation results | Number of reconciliation results. |

It may additionally display:

- Execution details.
- Verification details.
- Reconciliation details.
- Event reconciliation status.
- Event append attempt status.
- Restriction resolution status.
- Pre-execution barrier states.
- Coordination failure details.

If no coordination failure is reported, the CLI displays:

```text
No coordination failure reported.
```

One advancement is one Runtime processing request. It does not guarantee that all pending operations will complete.

### 5.9 status

**Syntax**

```text
status <operation-id>
```

Retrieves and displays the current operation snapshot through RuntimeApplicationInterface.

Example:

```text
runtime> status operation-1
```

Example output:

```text
Operation Status
----------------
Operation ID : operation-1
Lifecycle    : COMPLETED
Attempts     : 1

Attempt History
---------------
Attempt number : 1
Attempt ID     : attempt-1
Execution      : SUCCEEDED
Verification   : MATCH
```

The operation report includes:

- OperationId.
- Current lifecycle state.
- Number of attempts.
- Optional failure kind.
- Optional failure detail.
- Attempt number and AttemptId for each attempt.
- Execution status for each attempt.
- Verification outcome, when recorded.

If no registered operation is found:

```text
No registered operation found with ID: <operation-id>
```

The status command retrieves a snapshot. It does not advance or modify the operation.

### 5.10 events

**Syntax**

```text
events
```

Opens the Event Log Viewer.

The viewer uses the read-only event-history interface and provides live and historical event inspection.

It does not provide direct access to Event Logger internals.

The viewer has two main sections:

1. Live Logs.
2. Historical Records.

#### Event Log Viewer main menu

```text
========================================
          EVENT LOG VIEWER
========================================
1. Live Logs
2. Historical Records
0. Return to host application
========================================
```

#### Live Logs

Selecting option `1` obtains a fresh event-history snapshot and displays the available committed records.

The display includes:

| Field | Description |
|---|---|
| SEQUENCE | Event append sequence. |
| TIMESTAMP_UTC | Event timestamp in UTC. |
| DOMAIN | Event domain. |
| SOURCE | Component that produced the event. |
| EVENT TYPE | Type of event payload. |

Timestamps are displayed in ISO 8601 format with millisecond precision:

```text
YYYY-MM-DDTHH:MM:SS.mmmZ
```

The display also includes the total number of records.

Live Logs is a refreshed snapshot, not a continuously streaming event feed. Selecting the option again obtains a new snapshot.

#### Historical Records

Selecting option `2` opens the Historical Records menu.

```text
========================================
       HISTORICAL RECORDS MENU
========================================
1. Refresh and display records
2. Set or clear domain filter
3. Set or clear source filter
4. Set or clear event-type filter
5. Set or clear start timestamp
6. Set or clear end timestamp
7. Clear all filters
0. Return to Viewer menu
========================================
```

Historical filtering supports five dimensions:

**A. Domain filter**

| Selection | Domain |
|---|---|
| 0 | Any domain |
| 1 | RESTRICTION |
| 2 | RUNTIME |
| 3 | EXECUTION |
| 4 | DIAGNOSTIC |

**B. Source filter**

| Selection | Source |
|---|---|
| 0 | Any source |
| 1 | RESTRICTION_REGISTRY |
| 2 | OPERATION_REGISTRY |
| 3 | RUNTIME_CONTROLLER |
| 4 | ACTION_EXECUTOR |
| 5 | EVENT_LOGGER |

**C. Event-type filter**

| Selection | Event type |
|---|---|
| 0 | Any event type |
| 1 | RESTRICTION_REGISTERED |
| 2 | RESTRICTION_RELEASED |
| 3 | RESTRICTION_EXPIRED |
| 4 | EXECUTION_AUTHORIZATION_INTENT |
| 5 | LATE_RESOLUTION_WARNING |
| 6 | OPERATION_ATTEMPT_DISPOSITION |

**D. Start timestamp**

Accepts a timestamp in milliseconds since the Unix epoch or the literal:

```text
clear
```

The start timestamp is an inclusive lower bound.

**E. End timestamp**

Accepts a timestamp in milliseconds since the Unix epoch or the literal:

```text
clear
```

The end timestamp is an inclusive upper bound.

The timestamp must fall within the supported clock range.

**Filter behavior**

- Filters can be combined.
- Each filter update is applied to the current filter configuration.
- Refresh retrieves a fresh event-history snapshot and applies the current filters.
- Invalid filter selections leave the existing filter unchanged.
- Option `7` clears all historical filters.
- Option `0` returns to the Event Log Viewer main menu.

The viewer retains its filter configuration while the current viewer session remains active.

#### Returning to the CLI

Selecting `0` from the Event Log Viewer main menu returns to the host application.

The CLI can then accept another command.

### 5.11 quit

**Syntax**

```text
quit
```

Requests termination of the interactive CLI.

Example:

```text
runtime> quit
Leaving Reliable Agent Runtime CLI.
```

The command loop stops processing further commands.

## 6. Input Validation and Error Handling

The CLI performs basic command and argument validation before constructing action requests.

### 6.1 Command argument count

Each command checks its expected number of arguments.

For example:

```text
runtime> inspect SKU-1 LOCATION-A
```

Produces:

```text
Invalid arguments for command 'inspect'.
Expected: inspect <sku> <location> <expected-qty>
```

### 6.2 Numeric arguments

Quantities are parsed as unsigned 64-bit integers using `std::from_chars`.

The parser requires the entire input token to represent a valid integer.

Invalid input produces an appropriate numeric-argument error.

Examples include:

- Empty numeric arguments.
- Alphabetic input.
- Negative values.
- Numeric values followed by nonnumeric characters.
- Values outside the supported integer range.

### 6.3 Warehouse identifiers

The `inventory` command checks whether the supplied SKU and location are registered before reading inventory.

Action commands construct their ActionIntent and delegate environment-specific validation to the Runtime and Warehouse Environment Integration.

### 6.4 Unknown commands

An unknown command displays:

```text
Unknown command: <command>
Type 'help' to see available commands.
```

The command loop remains active.

## 7. Interactive Terminal Behavior

On Linux interactive terminals, the command loop provides additional terminal input handling.

### 7.1 Command history

The CLI maintains a history of up to ten nonblank commands.

The history is available during the current CLI session.

- Up arrow: Navigate toward older commands.
- Down arrow: Navigate toward newer commands.
- The unfinished input line is restored when navigating back beyond the newest history entry.

Blank commands are not added to history.

### 7.2 Ctrl+C

Pressing Ctrl+C cancels the current input line.

The command is cleared, and the CLI remains active.

It does not terminate the application.

### 7.3 Ctrl+D

Pressing Ctrl+D on an empty input line requests termination of the command loop.

If the current input line is not empty, Ctrl+D does not submit or terminate the current command.

### 7.4 Backspace

Backspace removes the last character from the current input line and redraws the prompt.

### 7.5 Terminal restoration

The Linux interactive input handler temporarily changes terminal settings to support character-by-character input and command history.

Terminal settings are restored when the interactive input handler exits.

### 7.6 Non-interactive input

When the application is not using the supported Linux interactive terminal path, it falls back to standard line-based input using `std::getline`.

The command parser and command handler remain the same.

## 8. Runtime Interaction Boundary

The CLI uses the following application-facing interface:

```cpp
submitAction()
advancePendingOperations()
getOperationSnapshot()
```

The CLI does not:

- Construct Runtime Operations directly.
- Assign OperationIds or AttemptIds.
- Modify operation lifecycle states.
- Create execution authorization.
- Invoke the Action Executor directly.
- Directly mutate Warehouse Simulator state through action commands.
- Write directly to Event Storage.
- Modify Runtime restrictions.

The inventory command is a read-only exception in the sense that it queries the Warehouse Simulator directly through its read-only interface.
It does not perform an agent action.

The Event Log Viewer reads committed event history through `IEventHistoryReader`.

## 9. Demonstration Workflow

The following sequence demonstrates a basic successful inspection using the default V1 fixture.

Start the application:

```bash
./build/runtime-app
```

Inspect the initial inventory:

```text
runtime> inventory SKU-1 LOCATION-A
```

Submit an inspection with the expected quantity:

```text
runtime> inspect SKU-1 LOCATION-A 5
```

The CLI reports the submission result and performs one runtime advancement.

Retrieve the operation identifier from the output and inspect its status:

```text
runtime> status operation-1
```

If additional runtime processing is required, request an explicit advancement:

```text
runtime> advance
```

Inspect the event history:

```text
runtime> events
```

Exit the application:

```text
runtime> quit
```

This workflow demonstrates the separation between action submission, runtime advancement, operation inspection, and event-history viewing.

## 10. V1 CLI Limitations

The V1 CLI is a demonstration and application-interaction layer for the Warehouse Simulator.

It is not a generalized agent interface or a production administration console.

Current limitations include:

- One configured Warehouse Simulator integration.
- Single-process, sequential interaction.
- No concurrent command execution.
- No network-facing command interface.
- No persistent command history.
- No continuously streaming Event Log Viewer.
- No direct operation cancellation command.
- No general-purpose agent registration or management.
- No generalized environment selection at runtime.

The CLI does not expose every Runtime Controller capability. It is intentionally limited to the operations needed for the V1 application demonstration.

Future expansion of the application-facing interface and broader agent integration capabilities is reserved for V2.

## 11. Related Documentation

- `README.md` — Project overview and build instructions.
- `docs/architecture.md` — Implemented V1 architecture.
- `docs/agent-integration.md` — V1 application-facing interface and agent integration boundary.
- `docs/v0.2/architecture_v0.2.md` — Frozen architecture baseline.
- `docs/v0.2/requirements_v0.2.md` — Frozen requirements baseline.
- `docs/v0.2/state-machine_v0.2.md` — Frozen state-machine baseline.
- `docs/v0.2/design-decisions_v0.2.md` — Frozen design decisions.
