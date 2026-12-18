# Reliable Agent Runtime and Recovery Engine

A C++17 project exploring reliable execution infrastructure for agentic systems.

The Reliable Agent Runtime separates an agent's decision-making from the reliability responsibilities involved in carrying out its actions.
It provides a controlled execution lifecycle with validation, admission control, execution tracking, outcome verification, recovery, reconciliation,
and event logging.

The V1 implementation demonstrates these capabilities through a deterministic Warehouse Simulator and an interactive command-line application.

## Project objectives

The project is designed around a central principle:

**An agent may request an action, but it must not bypass the runtime's execution controls.**

The runtime is responsible for coordinating the action lifecycle and maintaining authoritative operation state.
The agent-facing application interface exposes a limited set of operations without giving application clients direct control over internal runtime services.

Key objectives include:

- Separate agent decision-making from execution reliability.
- Validate action requests before execution.
- Control operation and execution-attempt lifecycles.
- Verify execution outcomes against expected outcomes.
- Distinguish confirmed success, confirmed failure, pending execution, and unknown outcomes.
- Apply bounded recovery and reconciliation.
- Prevent unsafe retries when execution effects are uncertain.
- Maintain an event history of relevant runtime activity.

## Architecture overview

The architecture separates the agent-facing application boundary from the internal execution infrastructure.

At a high level:

1. An application client submits an `ActionIntent`.
2. The Runtime Controller coordinates validation, admission, operation creation, and execution processing.
3. The execution layer interacts with the configured environment through its execution interface.
4. The verification layer evaluates the observed outcome.
5. Recovery and reconciliation components handle eligible failure and uncertainty scenarios.
6. Structured results and operation snapshots are made available to the application client.

The application layer exposes `RuntimeApplicationInterface`, which provides:

- `submitAction()`
- `advancePendingOperations()`
- `getOperationSnapshot()`

The Runtime Controller remains owned by the application composition root. Application clients do not receive direct access to the executor or internal runtime services.

For the detailed design baseline, see [`docs/v0.2/architecture_v0.2.md`](docs/v0.2/architecture_v0.2.md).

## V1 implementation

The current implementation includes:

- Runtime Controller and operation lifecycle management.
- Execution-attempt tracking and authorization.
- Action validation and admission control.
- Restriction Registry.
- Environment integration contracts.
- Warehouse Simulator and warehouse execution port.
- Execution result and effect-disposition reporting.
- Outcome verification.
- Recovery policy and bounded reconciliation.
- Event Logger and in-memory event storage.
- Event history viewing.
- Application-facing C++ interface.
- Interactive Warehouse CLI.

### Warehouse Simulator

The V1 application uses a configured Warehouse Simulator.

The initial application fixture contains:

| Item | Initial value |
|---|---|
| SKU | `SKU-1` |
| Locations | `LOCATION-A`, `LOCATION-B` |
| Capacity per location | 10 |
| Initial quantity at `LOCATION-A` | 5 |
| Initial quantity at `LOCATION-B` | 0 |

The supported warehouse actions are:

- Inventory inspection
- Stock receiving
- Stock picking
- Stock transfer

Stock transfer is handled by the simulator as an atomic operation.

## Requirements

- C++17-compatible compiler
- CMake 3.16 or newer
- Build tools supported by the selected CMake generator

The project has been developed and tested in a Linux environment.

## Build

### Using the build script

The repository includes a Bash helper script that configures the CMake build directory and builds all project targets.


```bash
chmod +x build.sh
./build.sh
```

The executable is generated at:


```
build/runtime-app
```

### Manual build

Alternatively, configure and build the project manually:


```bash
cmake -S . -B build
cmake --build build -j2
```

### Run the application


```bash
./build/runtime-app
```

The application starts an interactive Warehouse CLI.

The `--license` option displays the project's adopted MIT License and its SPDX identifier.

## CLI reference

| Command | Syntax | Purpose |
|---|---|---|
| `help` | `help` | Display available commands |
| `inventory` | `inventory <sku> <location>` | Inspect current inventory |
| `inspect` | `inspect <sku> <location> <expected-qty>` | Submit an inventory inspection |
| `receive` | `receive <sku> <location> <quantity> <expected-qty>` | Submit a stock-receiving action |
| `pick` | `pick <sku> <location> <quantity> <expected-qty>` | Submit a stock-picking action |
| `transfer` | `transfer <sku> <source> <destination> <quantity> <expected-source-qty> <expected-destination-qty>` | Submit a stock-transfer action |
| `advance` | `advance` | Advance pending runtime processing once |
| `status` | `status <operation-id>` | Inspect an operation snapshot |
| `events` | `events` | Open the Event Log Viewer |
| `quit` | `quit` | Exit the application |

After an action submission returns `OPERATION_ACCEPTED` or
`PRE_EXECUTION_EVENT_PENDING`, the CLI requests exactly one runtime
advancement. For other submission statuses, it returns to the prompt
without requesting advancement. Further processing remains explicit
through the `advance` command.

The `inventory` command is a read-only simulator query; it does not create a runtime operation.

## Tests

The project includes compile-time contract checks and a behavioral test executable.

Build the tests as part of the normal project build, then run:

```bash
ctest --test-dir build --output-on-failure
```

The behavioral test executable can also be run directly:

```bash
./build/runtime_behavioral_tests
```

The current verified behavioral test result is:

- 45 tests passed
- 0 tests failed

The test suite covers warehouse simulation, event logging, admission control, recovery, reconciliation, and Runtime Controller integration.

## V1 scope and limitations

V1 establishes the foundational runtime and a limited application-facing interface for interacting with it.

The `RuntimeApplicationInterface` provides three operations:

- `submitAction()` — submit an `ActionIntent` for runtime processing.
- `advancePendingOperations()` — explicitly advance pending runtime processing.
- `getOperationSnapshot()` — retrieve the current snapshot of an operation.

This interface was intentionally kept narrow in V1. It provides the essential capabilities needed by the Warehouse CLI and establishes a controlled boundary
for future in-process agent integrations. It does not yet provide a complete, generalized agent integration framework.

The V1 interface and runtime have the following limitations:

- The interface is designed for in-process C++ clients.
- It exposes a limited set of submission, advancement, and operation-inspection capabilities.
- It does not provide asynchronous notifications or event subscriptions to agent clients.
- It does not provide a generalized agent lifecycle or multi-agent coordination API.
- It does not expose a network-facing integration protocol.
- It does not provide concurrent or distributed execution.

**The V1 boundary is intentional.** The objective was to establish and validate the runtime's execution, verification, recovery, and reconciliation
foundations before expanding the integration surface. We stopped V1 at this limited application-facing interface rather than introducing additional
integration capabilities prematurely.

V2 is intended to expand both the runtime and its application-facing interface. Future work may include a more comprehensive agent integration API,
richer interaction and notification mechanisms, and additional integration capabilities. These are future development objectives, not features
currently implemented in V1.

Other V1 implementation boundaries include:

- Single-process and sequential execution.
- One configured Warehouse Simulator integration.
- In-memory event storage.
- No persistent event storage.
- No REST or gRPC interfaces.
- No external LLM service integration.
- No production-grade guarantees for external execution environments.

## Documentation

The following documents describe the implemented system and its verification.

| Document | Description |
|---|---|
| [Architecture](docs/architecture.md) | Implemented architecture, component responsibilities, ownership and execution flow. |
| [Agent Integration](docs/agent-integration.md) | V1 application-facing C++ interface and integration boundaries. |
| [CLI Reference](docs/cli-reference.md) | Commands, arguments, outputs and terminal behavior. |
| [Demonstration Tests](docs/demonstration-tests.md) | Manual demonstrations, observed results and demonstrated properties. |
| [Testing and Verification](docs/testing-and-verification.md) | Automated tests, compile-time checks and verification procedures. |
| [Limitations and Future Work](docs/limitations-and-future-work.md) | V1 limitations and potential future development. |

### Design Baseline

The frozen v0.2 design documents remain the authoritative design baseline:

- [Architecture](docs/v0.2/architecture_v0.2.md)
- [Requirements](docs/v0.2/requirements_v0.2.md)
- [State Machine](docs/v0.2/state-machine_v0.2.md)
- [Design Decisions](docs/v0.2/design-decisions_v0.2.md)

Historical v0.1 design records are retained in `docs/v0.1/`.

## Author and Collaboration

- **Author:** Ayush Vats
- **GitHub:** [Ayush-Vats0](https://github.com/Ayush-Vats0)
- **Contact:** 90127732+Ayush-Vats0@users.noreply.github.com

**AI assistance:** ChatGPT (GPT-6)

**Development period:** 28 October 2026 – 18 December 2026

**Collaboration model:** Human-directed, AI-assisted engineering involving architectural design discussions, requirements analysis, technical guidance,
implementation support, debugging, testing strategy, documentation, and code review.

The project was not built through a single large code-generation request. Instead, development followed an incremental discussion-and-learning approach.
We discussed architectural requirements, examined design alternatives, challenged assumptions, evaluated trade-offs, and established design decisions
before moving into implementation.

The work progressed through bounded engineering blocks. For each block, ChatGPT provided code and technical explanations.
The author reviewed and discussed the proposed implementation, created and integrated the source files locally, and performed the builds and tests incrementally.
Compilation errors, behavioral issues, and design questions were then examined collaboratively before proceeding to the next block.

ChatGPT was not granted direct access to the author's GitHub repository or local WSL Ubuntu development environment.
The author retained control of the repository, source files, local development environment, builds, tests, and Git operations throughout the project.

This process was intended not only to produce a working software system, but also to develop a clear understanding of its architecture, implementation, constraints,
and engineering decisions.

The resulting project represents a collaborative development process in which the human author directed the work, made the engineering decisions,
maintained the implementation, and verified the software, with ChatGPT serving as a technical discussion, design, and implementation assistant.

This is an independent project and is not an official OpenAI product, endorsement, or partnership.

## Technical Details

- **Language:** C++17
- **Build system:** CMake
- **Compiler:** GNU G++ (GCC)
- **Testing:** Compile-time contract checks, behavioral tests, and integration tests
- **Application:** Interactive Warehouse Simulator CLI
- **Integration:** In-process C++ Runtime Application Interface

## License

This project is distributed under the
[MIT License](LICENSE).

Copyright (c) 2026 Ayush Vats.
