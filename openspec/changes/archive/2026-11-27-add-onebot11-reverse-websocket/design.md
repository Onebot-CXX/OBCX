# Design

## Context

`WebSocketConnectionManager` mixes two concerns. Only a small part is about
dialing out: `connect`, `do_connect`, `run_client`, `schedule_reconnect` and
`on_connection`. The rest does not depend on who opened the socket:
`on_message` event dispatch, `send_legacy`, `StandardRequest`,
`ActionRequestTracker`, the epoch fence and origin capture. All of it works
against a `WebsocketClient`, which provides `send`, `close` and a read loop
over a Beast stream with a bounded write queue.

`OneBot11TransportCapability` holds a variant of
`WebSocketConnectionManager` or `HttpConnectionManager` and routes every send
path to it. `recipe.cpp` registers one recipe per (surface, transport).
`HttpConnectionManager` already owns an acceptor with a drainable shutdown
(`disconnect()` returns a `shared_future`). `parse_http` validates the listen
address and path. See proposal.md for motivation and the spec for behavior.

## Goals / Non-Goals

**Goals:**
- Add the reverse WebSocket server without duplicating event dispatch, action
  correlation, standard-action, or file-query code.
- Leave `transport.cpp` send paths and the forward WebSocket behavior
  unchanged.

**Non-Goals:**
- Separate `/api` and `/event` connections, several simultaneous peers, TLS on
  the listener, `X-Self-ID` filtering or trust. The self identity keeps coming
  from the existing refresh, so a new peer cannot bypass the origin checks.

## Decisions

### D1. Add a listen mode to `WebSocketConnectionManager`

`WebSocketConnectionManager` gains `listen(ListenerConfig)` next to
`connect(config)`. The two are mutually exclusive per manager; a second start
call is ignored with the existing "already running" warning.

Alternative: a separate `WebSocketServerConnectionManager`. Rejected because
`on_message`, `send_legacy` and `StandardRequest` (about 500 of 670 lines)
would be duplicated or moved behind a third abstraction. A mode switch costs
only the lifecycle code.

Because both modes are the same manager type, the `transport.cpp` variant,
`is_connected`, `send_action`, `StandardTransportAccess` and
`FileTransportAccess` need no change; they already report the WebSocket wire
transport.

### D2. Extract a `WebsocketPeer` interface

`WebsocketPeer` declares `send(message, eligible)` and `close()`.
`WebsocketClient` implements it; a new `WebsocketServerSession` implements it
with `beast::websocket::stream<beast::tcp_stream>` and the existing
`WebsocketWriteQueue`. `ConnectionState::client` and
`StandardRequest::client` become `shared_ptr<WebsocketPeer>`. The write
serialization and termination guarantees therefore come from the one queue
implementation, and the new spec's reliability requirement holds by
construction.

Alternative: make `WebsocketClient` accept an already-open socket. Rejected
because `run()` is built around resolve/connect/handshake and the token
decorator; bending it to also accept would blur two roles.

### D3. Authenticate before upgrade

`WebsocketServerSession` reads the HTTP upgrade request with
`http::async_read`, checks path, token and `X-Client-Role`, replies with 404,
401 or 403 on failure, and only calls `async_accept(request)` when the checks
pass. The whole sequence runs under `handshake_timeout_ms`. Tokens are taken
from `Authorization: Bearer` or the `access_token` query parameter, because
OneBot implementations differ, and compared in constant time. An empty
configured token disables the check, consistent with the existing QQ
`access_token` rule.

Alternative: `async_accept` first and close on bad auth. Rejected because an
unauthenticated client would then be a completed WebSocket peer for a moment.

### D4. Newest authenticated peer wins

On a successful handshake the manager increments `epoch`, calls
`requests->fail_all`, closes the previous peer on the strand, stores the new
peer and runs the existing `on_connection(epoch, {})`. The read handler is
created through `make_read_handler(epoch)` as today, so frames from a retired
peer fail the epoch check and are dropped.

Alternative: reject the new connection while one is active. Rejected because a
half-open TCP connection (peer crashed, no FIN) would keep the old connection
alive and lock the real peer out until keepalive expires.

### D5. Reuse validation and shutdown patterns from the HTTP listener

`listen_host` and `path` checks move from `parse_http` into shared helpers
used by both parsers. Shutdown follows `HttpConnectionManager::disconnect()`:
close the acceptor and the active peer immediately, return a `shared_future`
that completes when accept and handshake coroutines have drained, and never
block an io_context thread. Bind failure is reported from `start` using the
same mechanism the HTTP listener uses.

### D6. New recipe and component

A new recipe `onebot11.qq.reverse_websocket` and
`OneBot11ReverseWebSocketTransportComponent` (component id
`onebot11.transport.reverse-websocket`) select the new configuration type.
`make_plan` needs only `self_identity_refresh_interval` and `action_timeout`,
which the new connection struct provides. `configuration_digest` covers the
new table with no extra work.

## Risks / Trade-offs

- [Refactoring `WebsocketClient::client` users to `WebsocketPeer` touches the
  tested forward path] → Keep the interface to the two calls already used,
  change no logic, and rebuild and run the existing WebSocket tests.
- [Replace-newest lets any holder of the token displace the real peer] →
  Authentication happens first; the token is the same trust boundary as the
  forward transport. An `expected_self_id` can be added later without changing
  these specs' semantics.
- [Listener exposed on a non-loopback address with an empty token] → The
  token may legitimately be empty (matches QQ today), so this is the
  operator's choice; documentation states it.
- [Bind failure only visible at start, not in validation-only] → Required by
  the side-effect-free validation spec; the diagnostic names the address.

## Migration Plan

Purely additive. Existing configurations are unaffected. To use it, switch a
bot to `transport = "reverse_websocket"`, add the connection keys, and point
the OneBot implementation's reverse WebSocket URL at
`ws://<listen_host>:<listen_port><path>`. Rollback is switching the transport
back and restoring the forward connection keys.

## Open Questions

- Whether a later change should add the `/api` and `/event` split mode; it
  would be a new transport value and needs no change to this design.
