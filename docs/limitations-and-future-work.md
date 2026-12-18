# Limitations and Future Work

## 1. Purpose

This document describes the known limitations, deliberate scope boundaries, and potential future development directions of the Reliable Agent Runtime
and Recovery Engine.

The current release is V1. Its objective is to provide a reliable, controlled execution foundation for agent-proposed actions, including admission,
execution authorization, verification, recovery, reconciliation, and event recording.

V1 deliberately prioritizes correctness, explicit control boundaries, and explainable Runtime behaviour over broad integration or deployment capabilities.

The capabilities listed under future work are possibilities, not commitments or features included in V1.

## 2. Current V1 scope

V1 is a sequential, single-process C++ application with the following characteristics:

- The Runtime operates within one application process.
- The application uses one configured Warehouse Simulator environment.
- Runtime event storage is in memory.
- The application provides an interactive Warehouse CLI.
- An agent-facing integration boundary is provided through an in-process C++ interface.
- Runtime execution, verification, recovery, and reconciliation are coordinated through the Runtime Controller.
- Runtime operations and their associated state are managed within the running application.

These boundaries are intentional and define the supported scope of this release.

## 3. Known limitations

### 3.1 In-memory persistence

Runtime event records and event history are stored in memory.

Consequently:

- Event records do not survive application termination.
- Historical event queries operate on records available in the current application session.
- The application does not provide durable event storage or database-backed persistence.
- Restart recovery of previously active operations is not provided.

**Potential future direction:** Introduce a durable event-storage implementation and persistent operation-state management, while preserving the
existing event-storage and history-reader boundaries.

### 3.2 Simulated execution environment

V1 integrates with the Warehouse Simulator rather than a production warehouse, external service, or physical system.

The simulator provides a controlled environment for exercising action execution, effect confirmation, and postcondition verification.

However, simulator behaviour cannot establish the full range of failure characteristics found in real external systems.

**Potential future direction:** Implement additional environment adapters for real systems, with explicit handling of external execution acknowledgements,
uncertain outcomes, connectivity failures, and reconciliation requirements.

### 3.3 Sequential execution model

V1 is designed for sequential execution within a single process.

It does not provide:

- Concurrent multi-agent execution.
- Distributed operation coordination.
- Cross-process Runtime coordination.
- Distributed locking or consensus.
- Parallel execution across multiple Runtime instances.

**Potential future direction:** Investigate concurrency and distributed coordination only after defining the required ownership, authorization,
synchronization, and recovery guarantees.

### 3.4 In-process agent integration

The agent-facing interface is an in-process C++ integration boundary.

It allows a C++ component within the application process to submit an `ActionIntent` and interact with the supported Runtime application interface.

It does not provide a remote integration protocol.

In particular, V1 does not include:

- REST APIs.
- gRPC services.
- Message brokers.
- Network-based agent communication.
- An independently deployable agent client.

The interface also does not give an agent direct authority over Runtime operations, execution authorization, admission decisions, recovery, or
the environment execution port.

**Potential future direction:** Introduce a transport or service layer around the existing application boundary if independent agent processes need to
communicate with the Runtime.

### 3.5 No autonomous agent or LLM integration

V1 provides the execution and reliability infrastructure, not an autonomous agent implementation.

It does not include:

- An LLM connection.
- Prompt construction or management.
- Model selection or inference.
- Autonomous planning.
- Agent memory.
- Tool-selection or reasoning orchestration.
- Multi-agent collaboration.

The Runtime accepts proposed actions and controls whether and how those actions proceed. It does not generate agent decisions.

**Potential future direction:** Integrate an independently designed agent implementation through the existing agent-facing interface.
Model integration and agent reasoning should remain separate from Runtime execution authority.

### 3.6 Single configured environment

The application is configured around one Warehouse Simulator environment.

V1 does not provide dynamic environment discovery, runtime environment registration, or orchestration across multiple independent warehouse environments.

**Potential future direction:** Support multiple environment instances through an explicitly designed environment-management and routing mechanism,
while preserving Runtime authorization and environment boundaries.

### 3.7 Limited remote security infrastructure

Because V1 is an in-process application, it does not implement a remote-client security architecture.

It does not provide network authentication, remote identity management, transport security, or authorization infrastructure for independently connected clients.

This does not remove the Runtime's internal execution-authorization and admission controls. Those remain central to its design.

**Potential future direction:** If remote integration is introduced, define authentication, authorization, identity propagation, transport security,
and trust boundaries before exposing Runtime capabilities over a network.

### 3.8 Application and operational scope

V1 is an engineering application and demonstration environment. It is not a production deployment package.

It does not include a complete production operations platform such as:

- Cloud deployment automation.
- High availability.
- Multi-instance failover.
- Production monitoring and alerting infrastructure.
- Centralized log aggregation.
- Operational service-level objectives.
- Production environment provisioning.

The Runtime's event logging and CLI observability features should not be confused with a complete production monitoring platform.

**Potential future direction:** Develop deployment, observability, monitoring, and operational management capabilities as separate infrastructure work.

## 4. Deliberately excluded capabilities

The following capabilities are outside the V1 implementation scope:

| Capability | V1 status |
|---|---|
| LLM integration | Not included |
| Autonomous agent implementation | Not included |
| REST API | Not included |
| gRPC API | Not included |
| Message broker integration | Not included |
| Multi-agent orchestration | Not included |
| Concurrent Runtime execution | Not included |
| Distributed execution | Not included |
| Persistent event database | Not included |
| Production warehouse integration | Not included |
| Cloud deployment | Not included |
| Remote-client authentication infrastructure | Not included |

These exclusions are deliberate scope decisions. They should not be interpreted as evidence that the Runtime's core execution and recovery responsibilities
are incomplete.

## 5. Potential future development

Future development can be organized into several independent areas.

### 5.1 Persistence and restart recovery

Potential work:

- Durable event storage.
- Persistent operation records.
- Restart-time state recovery.
- Recovery of operations that were unresolved at shutdown.
- Event-history retention and archival policies.

The design must preserve the distinction between an operation's recorded history and the actual state of an external environment.

### 5.2 Real environment integration

Potential work:

- Production environment adapters.
- External execution acknowledgement handling.
- Idempotency and duplicate-effect protection.
- Query-based reconciliation.
- Environment health monitoring.
- Handling of delayed or uncertain external responses.

A real environment integration must not assume that a successful request submission proves that the intended effect occurred.

### 5.3 Agent and model integration

Potential work:

- A separate agent implementation.
- LLM-backed action proposal.
- Planning and decision-making components.
- Agent evaluation and policy integration.
- Agent-to-Runtime communication through the existing integration boundary.

The Runtime should retain control over admission, authorization, execution, and recovery regardless of how an action is proposed.

### 5.4 Remote and distributed integration

Potential work:

- REST or gRPC interfaces.
- Remote agent clients.
- Message-driven integration.
- Multiple Runtime instances.
- Distributed coordination and execution.
- Authentication and authorization for remote clients.

These capabilities require additional architectural work and should not be treated as simple extensions of the current in-process interface.

### 5.5 Concurrency and scalability

Potential work:

- Concurrent operation processing.
- Multiple agents.
- Multiple environment instances.
- Synchronization and resource ownership strategies.
- Execution scheduling and workload isolation.

Concurrency should be introduced only with clearly defined consistency, authorization, and recovery guarantees.

### 5.6 Production operations

Potential work:

- Cloud deployment.
- Operational monitoring and alerting.
- Centralized observability.
- Automated deployment and configuration management.
- High availability and failover.
- Operational diagnostics and service-level monitoring.

These capabilities would move the project beyond its current engineering and demonstration application scope.

## 6. Architectural principles to preserve

Future extensions should preserve the core responsibilities established in V1.

1. **Runtime authority:** The Runtime Controller remains responsible for lifecycle coordination and execution authorization.

2. **Admission before execution:** Agent-proposed actions must pass Runtime admission and applicable restrictions before execution.

3. **Explicit execution authorization:** An agent must not directly authorize or invoke environment effects.

4. **Verification as a separate responsibility:** Successful execution does not automatically imply that the expected outcome was achieved.

5. **Recovery based on effect knowledge:** Retry decisions must account for whether an operation produced no effect, a confirmed effect, or an unknown effect.

6. **Reconciliation before resolving uncertainty:** Unknown execution outcomes must not be treated as confirmed success or confirmed failure without adequate evidence.

7. **Observability:** Runtime events and operation history should remain available through defined interfaces rather than requiring consumers to access
   internal implementation details.

8. **Clear ownership and boundaries:** New application, agent, environment, and infrastructure components must not bypass established Runtime responsibilities.

These principles are architectural constraints for future development, not merely implementation preferences.

## 7. V1 completion boundary

V1 is intended to deliver a working Runtime Engine, a controlled Warehouse Simulator integration, an interactive application, an in-process agent-facing interface,
and supporting verification and documentation.

The project does not need an LLM, remote API, distributed execution system, or production deployment to satisfy this V1 objective.

Those capabilities may be considered in later versions or separate projects.

## 8. Summary

The Reliable Agent Runtime and Recovery Engine V1 establishes a controlled execution foundation for agent-proposed actions.

Its limitations primarily concern deployment scale, persistence, environment realism, concurrency, and external integration—not the central Runtime
responsibilities of admission, authorization, execution, verification, recovery, and reconciliation.

Future development should extend these capabilities without weakening the authority boundaries and reliability principles established in V1.
