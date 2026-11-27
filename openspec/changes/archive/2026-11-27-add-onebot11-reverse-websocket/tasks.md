# Tasks

Repository rule: do not add unit tests unless asked. Each task is verified by
a build, `treefmt`, configuration validation, or the manual check named in it.

## 1. Configuration and recipe

- [x] 1.1 Move the `listen_host` and `path` checks out of `parse_http` into shared helpers; verify `parse_http` accepts and rejects exactly what it did before by validating an existing HTTP configuration and one with a bad `event_path`
- [x] 1.2 Add `ReverseWebSocketConnection` and `parse_reverse_websocket` with the closed key set from the spec; verify a valid table parses, and a missing key, a `host` key, a hostname `listen_host` and a `path` containing `?` each fail with the full key path
- [x] 1.3 Add the `onebot11.qq.reverse_websocket` recipe, `OneBot11ReverseWebSocketTransportComponent` and the `reverse_websocket` catalog entry; verify validation-only on a sample configuration selects the recipe and opens no socket, and that a Telegram `reverse_websocket` bot is rejected
- [x] 1.4 Add the `reverse_websocket` transport to the configuration example and README transport list; verify the example passes the validation-only command

## 2. WebSocket peer abstraction

- [ ] 2.1 Add `WebsocketPeer` with `send` and `close`, make `WebsocketClient` implement it, and switch `ConnectionState::client` and `StandardRequest::client` to it; verify the project builds and the existing WebSocket reliability tests still pass
- [x] 2.2 Add `WebsocketServerSession` that reads the upgrade request, authenticates path, token (header or query, constant time) and client role, answers 404/401/403 on failure, and uses the shared write queue after accept; verify with `websocat` that a good token connects and a bad token, wrong path and `X-Client-Role: API` are refused

## 3. Listen mode in the connection manager

- [x] 3.1 Add `WebSocketConnectionManager::listen` with the acceptor, accept loop and `handshake_timeout_ms` handshake timer; verify bind failure on an occupied port fails start with a message naming the address, and a stalled handshake is closed
- [x] 3.2 On a successful handshake bump `epoch`, `fail_all`, close the previous peer and run `on_connection`; verify with two `websocat` clients that the second replaces the first, the first is closed, and frames from the first no longer produce events
- [x] 3.3 Handle peer disconnect by reporting disconnected once and waiting for the next connection without dialing; verify dropping the client reports false once and reconnecting reports true
- [x] 3.4 Implement shutdown that closes the acceptor, peer and pending handshakes and returns a drainable future in the style of `HttpConnectionManager::disconnect`; verify stopping with a pending action fails it once, refuses new connections, and frees the port

## 4. Transport wiring and end-to-end check

- [x] 4.1 Make `OneBot11TransportCapability::start` call `listen` for the reverse configuration and keep all send paths on the shared manager; verify `treefmt` is clean and the project builds with at least 6 parallel jobs
- [x] 4.2 Run OBCX with a reverse WebSocket bot and connect a real OneBot implementation; verify an event reaches an actor, an action gets its reply, a restart of the OneBot implementation recovers, and no token appears in the log
- [x] 4.3 Update the `README.md` description of the reverse WebSocket transport, including the note about empty tokens on non-loopback addresses; verify the documented configuration runs as written

## Verification notes

- Tasks 1.1–1.4, 2.2, 3.1–3.4, 4.1, and 4.3 passed. The loopback checks used Python WebSocket clients against OBCX and the connection manager. Neither the valid nor the rejected token appeared in captured logs.
- Task 2.1 remains open. The current root CTest suite has no registered tests. The archived action-timeout tests passed, but the archived write-queue test does not compile against the queue API that predates this change.
- Task 4.2 passed. The operator ran OBCX with LLOneBot on `0.0.0.0:43232` and confirmed it works.

## Workflow follow-up

- Archive the change after review and sync the delta specs.
- Remind the user to sign any unsigned commits with the provided shell loop.
