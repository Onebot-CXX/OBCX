# Spec Delta

## MODIFIED Requirements

### Requirement: A bot installation is a composition root
The process SHALL represent each enabled configured bot as one installation-scoped runtime that owns its identity, executor, component instances, capability registry, and lifecycle. The installation MUST NOT inherit provider, protocol, transport, messaging, media, moderation, command, or operation capability interfaces, and MUST NOT share transport connections across separate installations.

#### Scenario: OneBot installation is assembled
- **WHEN** a valid `onebot11.qq` installation is created
- **THEN** the process assembles its reviewed protocol, transport, ingress, and operation components under one installation owner without constructing a `QQBot` god object

#### Scenario: Telegram installation is assembled
- **WHEN** a valid `telegram.bot_api` installation is created
- **THEN** the process assembles its reviewed protocol, HTTP transport, ingress, operation, and command-catalog components without constructing a `TGBot` god object

#### Scenario: Satori installation is assembled
- **WHEN** a valid `satori.v1` installation is created
- **THEN** the process assembles its reviewed `satori.protocol`, `satori.transport`, `satori.event-ingress`, and `satori.operations` components under one installation owner with its own independent WebSocket and HTTP transport lifecycle

#### Scenario: Multiple Satori installations target the same server
- **WHEN** two enabled `satori.v1` installations point to the same Koishi server with different `(satori_platform, self_id)` pairs
- **THEN** each installation owns an independent runtime, capability registry, and transport connection without cross-installation multiplexing
