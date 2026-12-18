# Contributing

Thank you for your interest in contributing to the Reliable Agent Runtime and Recovery Engine.

Contributions such as bug reports, architectural discussions, documentation improvements, testing, and code changes are welcome.

## 1. Before Contributing

Please review the project's documentation before proposing changes, particularly:

- `README.md`
- `docs/architecture.md`
- `docs/agent-integration.md`
- `docs/testing-and-verification.md`
- `docs/limitations-and-future-work.md`
- `docs/v0.2/`

The versioned architecture, requirements, state-machine, and design-decision documents describe the project's established design baseline.

For substantial architectural changes, please open an issue or discussion before implementing them.

## 2. Project Scope

The current implementation targets C++17 and follows a sequential, single-process architecture.

The V1 implementation includes:

- Runtime lifecycle coordination.
- Action admission and validation.
- Execution authorization.
- Execution tracking.
- Verification and recovery.
- Reconciliation of uncertain execution outcomes.
- An in-process agent-facing interface.
- A Warehouse Simulator environment.

Proposals should respect the documented V1 scope and existing architectural boundaries.

## 3. Code Contributions

When submitting code:

- Keep changes focused on a clearly defined issue or improvement.
- Follow the existing C++17 implementation patterns.
- Preserve established ownership and architectural authority boundaries.
- Avoid bypassing Runtime Controller authorization or lifecycle coordination.
- Include appropriate tests for behavioral changes.
- Update relevant documentation when implementation behavior or interfaces change.
- Avoid unrelated refactoring in narrowly scoped contributions.

## 4. Testing and Verification

Before submitting a pull request, build the project and run the available tests.

The principal verification commands are:

```bash
cmake --build build -j2
ctest --test-dir build --output-on-failure
./build/runtime_behavioral_tests
```

Contributions should not introduce regressions in existing tests.

Please include the verification performed when describing your changes.

## 5. Bug Reports

When reporting a bug, include:

- A clear description of the problem.
- Steps to reproduce it.
- Expected behavior.
- Actual behavior.
- Relevant error messages or logs.
- Build environment details when relevant.

## 6. Pull Requests

A pull request should include:

- A concise explanation of the problem being addressed.
- A description of the implementation.
- Relevant testing and verification results.
- Documentation updates, where applicable.

Keep each pull request focused and make architectural implications explicit.

## 7. Attribution and Contributions

The project was originally conceived, architected, and developed by **Ayush Vats**.

Contributors retain copyright in their respective original contributions.

Accepted contributions may be acknowledged in the project's contributor records and Git history.

Please ensure that you have the right to submit any code, documentation, or other material you contribute under the project's MIT License.

By submitting a contribution, you agree that your contribution may be distributed under the MIT License.

## 8. License

This project is distributed under the [MIT License](LICENSE).

Contributions accepted into the project are intended to be distributed under the same license.

Thank you for helping improve the project.
