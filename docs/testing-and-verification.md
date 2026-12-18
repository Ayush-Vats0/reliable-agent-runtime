# Testing and Verification

## 1. Purpose

This document describes the testing and verification approach used for the Reliable Agent Runtime and Recovery Engine.

It records the different levels of verification, the responsibilities of each test layer, the commands used to execute the checks, and the results obtained
during project integration.

The purpose is to provide a reproducible account of the evidence supporting the V1 implementation.

Automated behavioral tests, compile-time contract checks, application-level integration checks, and manual demonstrations are treated as distinct forms of verification.

## 2. Verification Strategy

The project uses multiple verification layers.

### 2.1 Compile-Time Contract Verification

Compile-time tests validate structural and type-level requirements that can be checked by the C++ compiler.

These checks use compile-time assertions to verify properties such as:

- Type identity and field types.
- Constructor and assignment constraints.
- Enum and variant structure.
- Interface contracts.
- Required constructibility and type relationships.
- Data-model invariants that can be expressed at compile time.

These tests are compiled through the project's test build targets.

A successful build confirms that the applicable compile-time assertions hold for the compiled source.

### 2.2 Behavioral Testing

The project includes a behavioral test executable containing 45 test cases.

The tests cover the major Runtime subsystems and their expected behavior.

The principal areas include:

- Warehouse Simulator operations and inventory constraints.
- Event submission, validation, idempotency and FIFO processing.
- Event history and retrieval.
- Event append ambiguity and reconciliation.
- Admission Controller initialization, configuration and decision aggregation.
- Recovery Policy configuration and retry eligibility.
- Reconciliation processing limits and execution-result classification.
- Runtime Controller integration and end-to-end action processing.

The behavioral suite also exercises failure and uncertainty conditions that are not necessarily reproducible through the ordinary Warehouse CLI demonstration.

Examples include ambiguous event append outcomes, unresolved event records, reconciliation query limits, and retry-safety decisions.

### 2.3 Integration Verification

Automated integration coverage includes the Runtime Controller integration
tests in:

`tests/integration/runtime_controller_integration_test.cpp`

These tests exercise coordinated behavior across the Runtime components
and are compiled into the `runtime_behavioral_tests` executable.

The Environment Integration contract is separately checked through:

`tests/integration/environment_integration_contract_compile_time_test.cpp`

Application-level checks were also performed manually. These included:

- Application composition and initialization.
- RuntimeApplicationInterface integration through the Warehouse CLI.
- CLI action submission and result presentation.
- Operation status retrieval.
- Event Log Viewer integration.
- Application startup and shutdown.

These manual checks are documented separately in:

`docs/demonstration-tests.md`

The current CMake configuration does not contain a dedicated automated
CLI or application-level integration test target.

### 2.4 Manual Demonstration Verification

Manual demonstrations validate observable application behavior through the CLI and Event Log Viewer.

They include successful Warehouse operations, verification mismatches, retry-safety behavior, operation status inspection, event retrieval and filtering,
input validation, command history, and terminal interaction.

The detailed manual demonstration record is maintained separately in:

`docs/demonstration-tests.md`

Manual demonstrations are not treated as substitutes for automated behavioral tests.

## 3. Test Organization

The test source tree separates compile-time contract checks from behavioral and integration tests.

The recorded build output includes the following areas:

| Test area | Responsibility |
|---|---|
| `tests/` compile-time test sources | Type, structure and interface contracts |
| `tests/behavioral/warehouse/` | Warehouse Simulator behavior |
| `tests/behavioral/event_logger/` | Event Logger behavior |
| `tests/behavioral/admission_control/` | Admission and policy evaluation |
| `tests/behavioral/recovery/` | Recovery and reconciliation behavior |
| `tests/integration/` | Runtime Controller integration |
| `tests/behavioral/test_main.cpp` | Behavioral test executable entry point |

The behavioral tests are built into:

`runtime_behavioral_tests`

CTest is used to execute the registered behavioral test target.

## 4. Reproducing Verification

Run the following commands from the repository root.

### 4.1 Clean Build

```bash
cmake --build build --clean-first -j2
```

This rebuilds the project targets from a clean build state.

### 4.2 Execute the Test Suite

```bash
ctest --test-dir build --output-on-failure
```

This executes the tests registered with CTest and displays failure output when a test fails.

### 4.3 Inspect Individual Behavioral Test Cases

```bash
./build/runtime_behavioral_tests
```

This runs the behavioral test executable directly and displays the individual test-case results.

### 4.4 Check Patch Formatting

```bash
git diff --check
```

This checks the current Git diff for whitespace errors and related formatting problems.

## 5. Recorded Verification Results

The following results were obtained during the December 2026 integration and verification work.

| Verification | Recorded result |
|---|---|
| Clean CMake build | Passed |
| Compile-time test target compilation | Passed |
| Behavioral test cases | 45 passed, 0 failed |
| CTest | 1/1 passed |
| `git diff --check` | Passed |
| Application startup and shutdown | Passed |
| RuntimeApplicationInterface integration smoke test (CLI application path) | Passed |
| Application --help option | Passed |
| Application --license option | Passed |

The behavioral test executable reported 45 successful cases with no failures.

CTest reported one registered test, `runtime_behavioral_tests`, which completed successfully.

These results represent the recorded verification checkpoint. We have verified the final clean build, 45/45 behavioral tests, CTest 1/1, help/license checks,
and interactive CLI smoke test.

## 6. Verification Boundaries

The verification results should be interpreted within the project's V1 scope.

The automated suite provides evidence for the implemented component behavior and the tested Runtime integration paths.
It does not establish that every possible failure condition in a production environment has been exercised.

The manual Warehouse demonstrations validate observable application behavior, but the ordinary simulator does not reproduce every possible external
execution failure or uncertainty condition.

Some additional recovery and reconciliation conditions are covered by controlled automated tests rather than ordinary CLI demonstrations.

The V1 implementation is sequential and single-process, uses an in-memory event store, and integrates with a Warehouse Simulator.
It does not claim production deployment, distributed execution, persistent storage, or remote agent integration.

## 7. Relationship to Other Verification Documents

This document should be read alongside:

- `docs/demonstration-tests.md` — observed manual demonstrations and their outcomes.
- `docs/architecture.md` — component responsibilities and Runtime architecture.
- `docs/agent-integration.md` — the in-process agent-facing interface.
- `docs/limitations-and-future-work.md` — V1 limitations and future development boundaries.
- `docs/v0.2/` — frozen architecture, requirements, state-machine and design-decision records.

## 8. Verification Principle

Verification claims must remain proportional to the evidence obtained.

A successful compile establishes compile-time consistency for the compiled targets. A passing behavioral test establishes the behavior exercised by that test.
An integration check establishes the tested interaction between components. A manual demonstration establishes the observed application behavior for that scenario.

None of these should be represented as proof of untested behavior.

The project's verification record therefore distinguishes automated test results, application integration results, and manual demonstrations rather than
combining them into a single undifferentiated test count.
