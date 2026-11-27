# onebot11-reverse-websocket Specification

## Purpose
Define the OneBot11 reverse WebSocket server transport, where OBCX listens and a OneBot implementation connects to it, carrying events and actions on one connection.

## Requirements

### Requirement: Reverse WebSocket connection schema is closed and explicit
A `onebot11.qq` installation with transport `reverse_websocket` SHALL accept exactly the keys `listen_host`, `listen_port`, `path`, `access_token`, `handshake_timeout_ms`, `action_timeout_ms` and `self_identity_refresh_interval_ms`. Every key MUST be specified and no default SHALL be supplied. `access_token` SHALL be a secret reference whose resolved value MAY be empty.

#### Scenario: Valid reverse WebSocket table is parsed
- **WHEN** an enabled `onebot11.qq` installation selects `reverse_websocket` and supplies every key with valid values
- **THEN** parsing produces a typed installation plan without opening a socket

#### Scenario: Mandatory key is omitted
- **WHEN** the connection omits `handshake_timeout_ms` or any other mandatory key
- **THEN** parsing rejects the exact missing path instead of supplying a default, including for disabled installations

#### Scenario: Forward-connection key is configured
- **WHEN** the connection contains `host`, `port` or `connect_timeout_ms`
- **THEN** validation rejects the key with its full configuration path

### Requirement: Listen address, path and timeouts are validated
`listen_host` SHALL be an IP address literal without a scope and `listen_port` a valid port. `path` SHALL be an absolute path without whitespace, control characters, `?` or `#`. Both timeouts SHALL be positive.

#### Scenario: Listen address or path is invalid
- **WHEN** `listen_host` is a hostname or scoped address, or `path` does not start with `/` or contains `?`
- **THEN** validation rejects that path without echoing the access token

#### Scenario: Timeout is not positive
- **WHEN** `handshake_timeout_ms` or `action_timeout_ms` is zero or negative
- **THEN** validation rejects the exact key path

### Requirement: Listener is owned by the installation lifecycle
The transport SHALL begin listening on `listen_host:listen_port` when the installation starts and SHALL stop accepting new connections as soon as it stops. Validation-only and reload validation MUST NOT open the listener. If the address cannot be bound, installation start SHALL fail with a diagnostic naming the address, and the installation MUST NOT report itself connected.

#### Scenario: Installation starts
- **WHEN** the installation starts with a valid configuration
- **THEN** the listener accepts upgrade requests on the configured address, and the transport reports not connected until a peer is authenticated

#### Scenario: Port is already in use
- **WHEN** the configured port is bound by another process at start
- **THEN** start fails with a diagnostic naming the address and no peer is ever reported connected

#### Scenario: Configuration is only validated
- **WHEN** the process runs validation-only
- **THEN** no listener is opened

### Requirement: Upgrade is authenticated before acceptance
The listener SHALL accept a WebSocket upgrade only when the request path equals the configured `path`, the token matches when the configured token is non-empty, and the client role is `Universal` or absent. Rejected requests SHALL receive an HTTP error and MUST NOT become peers. The token MAY come from an `Authorization: Bearer` header or an `access_token` query parameter, MUST be compared in constant time, and MUST NOT appear in logs or diagnostics.

#### Scenario: Valid upgrade
- **WHEN** a request arrives on the configured path with the correct bearer token
- **THEN** the upgrade is accepted and the connection becomes the active peer

#### Scenario: Token in query string
- **WHEN** a request carries the correct token as the `access_token` query parameter and no header
- **THEN** the upgrade is accepted

#### Scenario: Wrong or missing token
- **WHEN** the configured token is non-empty and the request carries a different or no token
- **THEN** the request is answered with an authentication error and no peer is created

#### Scenario: Empty configured token
- **WHEN** the configured token is empty
- **THEN** a request on the correct path is accepted without a token

#### Scenario: Wrong path
- **WHEN** a request targets a path other than the configured path
- **THEN** the request is answered with a not-found error and no peer is created

#### Scenario: Unsupported client role
- **WHEN** a request declares client role `API` or `Event`
- **THEN** the request is rejected and no peer is created

### Requirement: Unfinished upgrades are bounded
An upgrade that does not complete within `handshake_timeout_ms` SHALL be closed and MUST NOT become a peer.

#### Scenario: Handshake stalls
- **WHEN** a connection does not finish its upgrade within `handshake_timeout_ms`
- **THEN** the connection is closed and no peer is created

### Requirement: One active peer carries events and actions
The transport SHALL treat the authenticated connection as both the inbound event channel and the outbound action channel, and SHALL deliver events, correlate action replies, and complete standard actions and file queries through the same observable behavior as the forward WebSocket transport. Before any peer is authenticated, every action MUST fail with the established "no available WebSocket client" failure.

#### Scenario: Event arrives
- **WHEN** the active peer sends an event frame
- **THEN** the event is delivered to ingress as it would be from the forward WebSocket transport

#### Scenario: Action is sent
- **WHEN** an action is submitted while a peer is active and the peer replies with the matching echo before the action deadline
- **THEN** the caller receives that reply once

#### Scenario: Action without a peer
- **WHEN** an action is submitted before any peer has authenticated or after the peer left
- **THEN** it fails immediately with the no-available-client failure

### Requirement: A new authenticated peer replaces the previous peer
When a second connection authenticates while a peer is active, the transport SHALL retire the previous peer, fail every action still pending on it with a transport failure, close its connection, and make the new connection the sole peer. Frames from the retired peer MUST NOT be delivered as events and MUST NOT complete any action.

#### Scenario: Peer reconnects after a half-open connection
- **WHEN** a peer connects again while the transport still holds its earlier, unresponsive connection
- **THEN** the new connection becomes active, the earlier connection is closed, and its pending actions fail

#### Scenario: Late frame from retired peer
- **WHEN** the retired connection delivers a frame after replacement
- **THEN** the frame is ignored

### Requirement: Peer disconnect is reported and recovery waits for the peer
When the active peer disconnects, the transport SHALL report a disconnected state once, fail every pending action with a transport failure, and then wait for the next authenticated connection. It MUST NOT dial out. A later authenticated connection SHALL report connected again.

#### Scenario: Peer drops
- **WHEN** the active connection closes with actions pending
- **THEN** each pending caller completes once with a transport failure, the connection callback reports false once, and the listener keeps accepting

#### Scenario: Peer returns
- **WHEN** an authenticated connection arrives after a disconnect
- **THEN** the connection callback reports true and new actions are sent on it

### Requirement: Shutdown releases the listener and peer
On stop or destruction the transport SHALL immediately stop accepting connections, close the active peer and pending handshakes, fail pending actions, and release the listening port once in-flight work has drained. Stopping MUST NOT block an io_context thread.

#### Scenario: Installation stops with a peer connected
- **WHEN** the installation stops while a peer is active and an action is pending
- **THEN** new upgrades are refused, the peer is closed, the pending action fails once, and the port is released after drain

#### Scenario: Stop during handshake
- **WHEN** the installation stops while an upgrade is unfinished
- **THEN** that connection is closed and never becomes a peer

### Requirement: Peer connections obey WebSocket reliability guarantees
Writes on a reverse WebSocket peer SHALL be serialized and bounded, and writer termination SHALL retire every admitted sender, exactly as required of the forward WebSocket client by the `websocket-runtime-reliability` capability.

#### Scenario: Concurrent sends on a peer
- **WHEN** several actions are sent concurrently on the active peer
- **THEN** exactly one write is in flight at a time and each caller completes once with the outcome of its own write

#### Scenario: Peer closes under backpressure
- **WHEN** the peer disconnects with queued and backpressured senders
- **THEN** all of them reach bounded terminal failure and the queue retains no waiters
