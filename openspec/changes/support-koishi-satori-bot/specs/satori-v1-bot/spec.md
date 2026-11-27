# Spec Delta

## Purpose

Define the Satori v1 (Koishi) client protocol integration, bounded XML-like element codec, single-account per-installation transport, portable operation mapping, and Satori-namespaced SDK extensions.

## ADDED Requirements

### Requirement: Satori v1 WebSocket session establishes and filters one target login
Each Satori installation SHALL connect to `{base_path}/v1/events`, authenticate with an `IDENTIFY` frame carrying its configured bearer token and optional resume `sn`, maintain liveness via `PING`/`PONG` heartbeats, and validate that `READY` advertises the configured `(satori_platform, self_id)`. Inbound `EVENT` frames SHALL be admitted only when their login matches `(satori_platform, self_id)`; events for other logins MUST be discarded without side effects.

#### Scenario: Matching login becomes ready
- **WHEN** the Satori WebSocket receives a `READY` frame whose `logins` list contains the configured `(satori_platform, self_id)`
- **THEN** the installation records the matching self identity in its cache and begins admitting events for that login

#### Scenario: Configured login is absent from READY
- **WHEN** the Satori WebSocket receives a `READY` frame that does not contain the configured `(satori_platform, self_id)`
- **THEN** the installation fails closed for that session, leaves self identity unavailable, and does not guess another login

#### Scenario: Event belongs to another login on the same server
- **WHEN** an `EVENT` frame arrives on the WebSocket with a different `login.platform` or `login.user.id`
- **THEN** the installation discards the event without publishing it to actor ingress

#### Scenario: Connection drops after receiving events
- **WHEN** the WebSocket disconnects after processing sequence number `sn`
- **THEN** reconnection sends `IDENTIFY` with the last committed `sn` to resume event delivery

### Requirement: Satori v1 HTTP RPC targets one configured login per installation
Outbound Satori actions SHALL send `POST {base_path}/v1/<resource>.<method>` requests with `Authorization: Bearer <token>`, `Satori-Platform`, and `Satori-User-ID` headers bound to the owning installation's configured login, enforcing configured timeouts and HTTP response byte limits. Provider HTTP errors and malformed responses SHALL map to typed `BotOperationError` values with redacted diagnostics and accurate submission safety.

#### Scenario: Action executes against configured login
- **WHEN** an installation invokes `message.create`
- **THEN** the HTTP request targets `{base_path}/v1/message.create` with the installation's bearer token, `Satori-Platform`, and `Satori-User-ID` headers

#### Scenario: Provider rejects credentials or returns an error status
- **WHEN** the Satori server responds with HTTP 401, 403, 404, 429, or 5xx
- **THEN** the operation fails with a typed `BotOperationError` that omits credentials and reflects retryability and submission safety

### Requirement: Satori message element codec is bounded and bidirectional
The Satori adapter SHALL parse and serialize Satori XML-like message element markup under explicit bounds on node count, nesting depth, attribute count, and byte length, decoding and escaping XML entities accurately. Supported elements (`text`, `at`, `quote`, `img`, `audio`, `video`, `file`, `br`, `a`) SHALL map bidirectionally with OBCX `MessageBody` and `ReceivedBody`; unknown inbound elements SHALL degrade deterministically without fabricating media or authority.

#### Scenario: Inbound markup with reply, mention, text, and image is normalized
- **WHEN** a `message-created` event contains `<quote id="m1"/><at id="u2"/> hello<img src="https://example.invalid/a.png"/>`
- **THEN** normalization produces a typed `MessageReceived` with reply reference `m1`, a mention of `SatoriUserId{"u2"}`, literal text, and an installation-scoped inbound media receipt

#### Scenario: Outbound MessageBody is serialized to Satori elements
- **WHEN** an actor sends a `MessageBody` containing text with XML special characters, a `UserRef` mention, and a reply target
- **THEN** serialization produces valid escaped Satori markup with `<quote>`, `<at>`, and text content without caller-supplied raw XML

#### Scenario: Malformed or oversized inbound markup is received
- **WHEN** an inbound event exceeds element node, attribute, or nesting bounds
- **THEN** the adapter rejects or bounds the payload safely without unbounded recursion or memory growth

### Requirement: Satori media upload and inbound media reading remain bounded and scoped
Outbound media attachments sent via Satori SHALL upload bytes through `POST {base_path}/v1/upload.create` using caller-bounded file reads or owned byte buffers before referencing the returned URL in `message.create`. Inbound `bot.media.read` SHALL accept only valid installation-scoped `SatoriMediaId` receipts captured from admitted events and MUST enforce caller byte limits without trusting arbitrary caller-supplied URLs.

#### Scenario: Local file or bytes attachment is sent
- **WHEN** `bot.message.send` includes an image or file attachment for a Satori conversation
- **THEN** the adapter uploads the bounded media payload via `upload.create` and sends the resulting `<img/>` or `<file/>` element in `message.create`

#### Scenario: Unregistered or cross-installation media ID is requested
- **WHEN** `bot.media.read` receives a `SatoriMediaId` not bound to an admitted receipt for that installation
- **THEN** the operation fails with a definitely-not-submitted validation error and performs no HTTP fetch

### Requirement: Satori implements common portable operations and namespaced extensions
A Satori installation SHALL advertise and execute the common portable operations (`bot.message.send`, `bot.message.delete`, `bot.self.get`, `bot.member.get`, `bot.reply.resolve`, `bot.media.read`, `bot.capabilities.get`) plus explicitly typed Satori extensions (`satori.user.get`, `satori.guild.get`, `satori.channel.get`, `satori.guild_member.get`, `satori.message.update`, `satori.reaction.create`, `satori.reaction.delete`) without exposing an arbitrary raw RPC escape hatch.

#### Scenario: Portable member lookup targets a guild channel
- **WHEN** `bot.member.get` targets a `SatoriConversationId` with `Kind::Channel` and a `guild_id`
- **THEN** the adapter calls `guild.member.get` (falling back to `user.get` for direct conversations) and returns normalized member fields

#### Scenario: Satori-namespaced message edit and reaction are invoked
- **WHEN** an actor submits `satori.message.update`, `satori.reaction.create`, or `satori.reaction.delete` to a `satori.v1` installation
- **THEN** the adapter validates the scoped references, executes the corresponding Satori v1 endpoint, and returns a typed outcome

#### Scenario: Arbitrary Satori endpoint dispatch is attempted
- **WHEN** a caller submits an unregistered action name to a Satori installation
- **THEN** dispatch rejects the request before provider I/O
