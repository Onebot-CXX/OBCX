# Proposal

## Why

OBCX can only reach a OneBot11 implementation by dialing it (forward
WebSocket) or by receiving HTTP POST reports. Many deployments (NapCat,
LLOneBot, go-cqhttp) sit behind NAT, restart often, or are configured to dial
out to the bot. They offer a reverse WebSocket client and cannot be reached by
OBCX. Without a reverse WebSocket server, those deployments cannot use OBCX
without an extra proxy.

## What Changes

- Add a new OneBot11 transport `reverse_websocket` for surface `onebot11.qq`.
  OBCX listens on a configured address and accepts a OneBot implementation's
  Universal reverse WebSocket connection. The one connection carries events
  inbound and actions plus their replies.
- Add a closed connection schema for the transport. Every key is mandatory and
  has no default: `listen_host`, `listen_port`, `path`, `access_token`,
  `handshake_timeout_ms`, `action_timeout_ms`,
  `self_identity_refresh_interval_ms`.
- Authenticate the WebSocket upgrade by exact path, access token and client
  role before the connection is accepted.
- Keep one active peer at a time. A newly authenticated peer replaces the
  previous one and retires its pending actions.
- Reuse the existing action correlation, event ingress, standard-action and
  file-query paths unchanged for the new transport.
- Document the new transport in `README.md`.
- No breaking changes. Existing `websocket` and `http` transports are
  unchanged.

## Capabilities

### New Capabilities

- `onebot11-reverse-websocket`: Behavior of the OneBot11 reverse WebSocket
  server transport: listening, upgrade authentication, single active peer
  with replacement, disconnect handling, and shutdown.

### Modified Capabilities

- `bot-installation-configuration`: The supported surface/transport matrix
  gains `onebot11.qq` with `reverse_websocket`.

## Impact

- Code: `src/onebot11/network/websocket/`, `src/network/`
  (WebSocket peer abstraction and a server-side session),
  `src/onebot11/bot/{configuration,transport,recipe}.cpp`, matching headers
  under `include/`.
- Configuration: new `transport = "reverse_websocket"` connection table;
  `access_token` is a `{ secret = "<name>" }` reference like other
  transports.
- Docs: `README.md` transport list and example.
- No new third-party dependencies (Boost.Beast is already used).
- Out of scope: separate `/api` and `/event` connections, several peers at
  once, TLS on the listener, and filtering by `X-Self-ID`.
