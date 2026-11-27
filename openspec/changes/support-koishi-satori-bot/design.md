# Design

## Context

See `proposal.md` for motivation and scope.

OBCX's bot runtime uses a capability-based component architecture (`BotPlatformCatalog` -> `BotInstallationPlan` -> installation-scoped `BotComponent` graph) with closed, strongly typed platform IDs (`obcx::bot::Platform` and `std::variant` IDs in `include/core/bot/bot_ids.hpp`), strict zero-default configuration (`core::configuration`), secret-file-only credentials (`{ secret = "<name>" }`), and shared async networking (`network::HttpClient` over curl/Asio and `network::WebSocketClient`).

Koishi exposes its external bot API through the Satori v1 protocol (`@koishijs/plugin-server-satori`):
- Events are pushed over a WebSocket endpoint (`{base_path}/v1/events`) using signal frames (`op=0 EVENT`, `op=1 PING`, `op=2 PONG`, `op=3 IDENTIFY`, `op=4 READY`, `op=5 META`).
- Actions are executed over HTTP (`POST {base_path}/v1/<resource>.<method>`) with `Authorization: Bearer <token>`, `Satori-Platform`, and `Satori-User-ID` headers.
- Identifiers (`channel.id`, `guild.id`, `user.id`, `message.id`) are arbitrary UTF-8 strings, and message content is encoded as XML-like element markup.

Meanwhile, `src/core/actor/command_availability.cpp` currently hardcodes `scope.platform != "telegram" && scope.platform != "qq"` and embeds platform-specific topic rules directly inside pure free functions (`valid_scope`, `matches`), whereas the rest of `src/core/` already resolves platforms through `BotPlatformCatalog`.

## Goals / Non-Goals

**Goals:**
- Integrate Koishi / Satori v1 as a first-class platform (`Platform::Satori`, surface `satori.v1`, transport `satori`, ingress platform `satori`) mirroring the structure and safety invariants of `onebot11` and `telegram`.
- Preserve the strict 1-installation = 1-runtime = 1-connection architecture without introducing cross-installation connection multiplexing or new top-level `bots.*` configuration rules.
- Provide a bounded, memory-safe Satori XML-like element codec and receipt-scoped inbound media handling (no arbitrary caller-supplied URL fetching).
- Decouple `command_availability.cpp` from hardcoded platform string whitelists by delegating platform registration and topic-capability checks to `CommandScopeResolver` + `BotPlatformCatalog` / `PlatformAdapter`.
- Keep existing `local_actor/` repositories compiling cleanly after expanding `Platform` and ID `std::variant`s.

**Non-Goals:**
- Sharing a single Satori WebSocket/HTTP connection across multiple `bots.<installation_id>` entries.
- Full Satori standard admin/moderation/pagination surface (`guild.list`, `channel.list`, `guild.member.list`, `guild.member.kick/mute`, `friend.approve`, etc.) — deferred to a follow-up standard-SDK change.
- Upgrading `local_actor/obcx-message-store` SQLite schema to store non-integer string IDs (deferred to a separate storage change).
- Writing unrequested unit test suites unless explicitly asked by the user.

## Decisions

### 1. Single-installation-per-account routing (no connection multiplexing)
- **Decision**: Each `[bots.<installation_id>]` with `surface = "satori.v1"` and `transport = "satori"` owns an independent `SatoriTransportCapability` (one WS event connection + HTTP client usage). Its `[bots.<installation_id>.connection]` explicitly specifies `satori_platform` and `self_id` alongside connection parameters (`host`, `port`, `base_path`, `use_tls`, `access_token = { secret = "..." }`, `connect_timeout_ms`, `action_timeout_ms`, `heartbeat_interval_ms`, `self_identity_refresh_interval_ms`).
- **Rationale**:
  - Preserves OBCX's installation isolation, independent `SelfIdentityCache`, independent failure/reconnect lifecycles, and unchanged top-level `bots.*` config semantics.
  - Still supports connecting to a single Koishi process hosting multiple bots (each `bots.<id>` targets its own `(satori_platform, self_id)` and drops WS `EVENT` frames from other logins) without forcing users to split Koishi into separate `server-satori` endpoints.
- **Alternatives considered**:
  - *Connection multiplexing across multiple `bots.*` entries*: Rejected because saving 2–3 local WS/HTTP connections does not justify breaking installation isolation and inventing multi-account config schemas.
  - *Omitting `satori_platform` / `self_id` and auto-selecting from `READY`*: Rejected because it breaks whenever one Koishi server hosts more than one adapter/account.

### 2. Typed string-based Satori IDs in `bot_ids.hpp`
- **Decision**: Add `Platform::Satori = 3` (`satori.v1`) and strongly typed structs:
  - `SatoriConversationId { Kind::Direct = 1 | Kind::Channel = 2, std::string channel_id, std::optional<std::string> guild_id }` (bounded UTF-8 non-empty identifiers; `Direct` disallows `guild_id` or keeps it optional only when `Channel`).
  - `SatoriUserId { std::string id }`
  - `SatoriMessageId { std::string id }`
  - `SatoriMediaId { Kind::Image = 1 | Audio = 2 | Video = 3 | File = 4, std::array<uint8_t, 16> store_uuid, std::uint64_t sequence, std::array<uint8_t, 16> nonce_uuid }`
- **Rationale**: Satori IDs are non-numeric across sub-platforms (Discord snowflakes, QQ openids, Matrix/Telegram strings). Using `SatoriMediaId` binary receipt fields mirrors `OneBotReceivedReceiptId` so inbound media read authority stays bound to admitted events in the process-local receipt store and cannot be forged from arbitrary URLs.
- **Validation update**: Replace the binary ternary `value == Platform::OneBot11 ? 0U : 1U` in `detail::validate_scoped_id` with an explicit `switch (value)` covering `OneBot11 -> 0U`, `Telegram -> 1U`, `Satori -> 2U` (and `MediaIdentityId`/`MediaGroupId` returning `std::variant_npos` for non-Telegram platforms).

### 3. Decoupling `command_availability` via `PlatformAdapter` capability
- **Decision**:
  - Add `[[nodiscard]] virtual auto supports_topics() const noexcept -> bool { return false; }` (or explicit override on every adapter: `true` for Telegram, `false` for OneBot11 and Satori) on `obcx::core::PlatformAdapter`.
  - In `src/core/actor/command_availability.cpp`:
    - `valid_scope` validates `obcx::bot::detail::valid_bot_id(scope.platform)`, `valid_id(scope.bot)`, `valid_id(scope.group_id)`, and topic-selector structural invariants (`None`/`Any` have `!topic_id`; `Exact` has `topic_id && *topic_id > 0`). No platform name strings are hardcoded.
    - `matches` validates `valid_scope(scope)`, group conversation kind, platform/bot/group equality, and `(!subject.topic_id || *subject.topic_id > 0)` plus `TopicSelection` matching.
  - In `src/core/runtime/command_scope_resolver.cpp`:
    - `resolve_group` already resolves the installation via `configured_installation` (which verifies the enabled installation, `BotPlatformCatalog::ingress_platform`, and `platform_adapter`). Extend it to reject `scope.topic != TopicSelection::None` whenever `!platform_adapter->supports_topics()`.
- **Rationale**: Eliminates the single remaining hardcoded `"qq"`/`"telegram"` check in `src/core/` without introducing global mutable registries (which violate `bot-component-runtime` rules) and keeps `valid_scope`/`matches` pure and `noexcept`.

### 4. Bounded XML-like Satori Element Codec
- **Decision**: Implement a dedicated, non-recursive (iterative stack-based) XML-like element parser and serializer in `include/satori/adapter/element_codec.hpp` and `src/satori/adapter/element_codec.cpp` with explicit limits (max input bytes, max elements, max depth, max attributes per element).
- **Rationale**: Satori markup is a small XML subset (tags, self-closing tags, attributes, `&amp;/&lt;/&gt;/&quot;/&apos;/&#...;` entities). An iterative bounded parser avoids adding a third-party XML dependency, prevents stack overflow on crafted inputs, and gives exact control over bidirectional mapping to OBCX `MessageBody` / `ReceivedBody`.
- **Mapping**:
  - Inbound: literal text -> `TextRun`, `<br/>` -> newline, `<at id="..."/>` -> `Mention` (`UserRef`), `<at type="all"/>` / `<at type="here"/>` -> literal/mention observation, `<quote id="..."/>` -> `ReplyInfo`, `<img src="..."/>`, `<audio src="..."/>`, `<video src="..."/>`, `<file src="..."/>` -> receipt-registered `MediaRef` (`SatoriMediaId`), `<a href="...">` -> text + href preservation, unknown elements -> deterministic text/child-text degradation without minting media authority.
  - Outbound: `Reply` -> `<quote id="..."/>`, `TextRun` (escaped) / `Mention` -> `<at id="..."/>`, media blocks (`Image`, `Animation`, `Video`, `Audio`, `File`) -> upload via `POST {base_path}/v1/upload.create` (multipart/form-data using `BoundedFileReader` or owned bytes) -> emit `<img/>`/`<video/>`/`<audio/>`/`<file/>` with the returned asset URL.

### 5. Component Graph & Operations Surface
- **Recipe (`satori.v1.satori`)**:
  1. `satori.protocol` -> provides `satori.protocol`
  2. `satori.transport` -> requires `satori.protocol`, provides `satori.transport`
  3. `satori.event-ingress` -> requires `satori.protocol`, `satori.transport`, provides `bot.events`
  4. `satori.operations` -> requires `satori.protocol`, `satori.transport`, provides `bot.operations`
- **Operations registered in `satori.operations`**:
  - Portable: `bot.message.send`, `bot.message.delete`, `bot.self.get`, `bot.member.get`, `bot.reply.resolve`, `bot.media.read`, `bot.capabilities.get`.
  - Satori extensions (`include/satori/bot/operations.hpp`, `actions.hpp`, `client.hpp`): `satori.user.get`, `satori.guild.get`, `satori.channel.get`, `satori.guild_member.get`, `satori.message.update`, `satori.reaction.create`, `satori.reaction.delete`.
- **SelfIdentityCache integration**:
  - Updated authoritatively from WS `READY` (validating matching `(satori_platform, self_id)`) and periodic `POST {base_path}/v1/login.get` refresh on `self_identity_refresh_interval_ms`, using `SelfIdentityOrigin` validation identical to OneBot11/Telegram.
- **SDK / CMake / ABI**:
  - Add `OBCX_SATORI_RUNTIME_SOURCES` -> `obcx_satori_runtime_objects` linked into `obcx_core`.
  - Add `bot_satori_sdk` (`obcx::bot_satori_sdk`) INTERFACE target linking `bot_common_sdk` and install public headers under `include/obcx/satori/bot/`.
  - Bump `OBCX_ACTOR_ABI_GENERATION` from `3` to `4` in `src/CMakeLists.txt` because adding `Satori*` alternatives to `ConversationId`, `UserId`, `MessageId`, and `MediaId` changes binary layout.

## Risks / Trade-offs

- **[ABI Generation Bump]** Adding `Satori*` to core `std::variant` IDs changes layout and requires bumping `OBCX_ACTOR_ABI_GENERATION` (`3 -> 4`) and rebuilding actors against the updated SDK. -> Mitigation: Keep `local_actor/` compile-compatible in this change; existing actor rebuild workflow (`scripts/actor_build.py`) enforces matching ABI generation automatically.
- **[Satori server header version quirks]** Older Satori v1 servers used `X-Platform` / `X-Self-ID`, whereas current Satori v1 specifies `Satori-Platform` / `Satori-User-ID`. -> Mitigation: Implement standard Satori v1 `Satori-Platform` and `Satori-User-ID` headers (matching current `@koishijs/plugin-server-satori`); verify against the target Koishi instance during live integration.
- **[Satori `upload.create` optionality on some servers]** Some minimal Satori implementations might not implement `upload.create` or may return non-200 on multipart uploads. -> Mitigation: Surface clear, redacted `BotOperationError` with `DefinitelyNotSubmitted` safety before `message.create` is called, rather than falling back to inline `data:` URIs silently.
- **[Downstream `local_actor/` exhaustive `Platform` / `std::variant` handling]** Existing actors (`obcx-message-store`, `obcx-message-bridge`, `obcx-persona`, `chat_llm`, `obcx-exhentai-fetch`) assume 2 platforms in some `switch`/`std::visit` helpers. -> Mitigation: Audit and update exhaustive switches/visitors to reject unsupported `Platform::Satori` cleanly without changing their existing QQ/Telegram runtime behavior or DB schemas.

## Migration Plan

1. Implement core contract & `command_availability` decoupling, then build `obcx_core` with the new Satori module.
2. Verify all maintained `local_actor/` repositories compile cleanly against the updated SDK (ABI generation 4).
3. Run `treefmt` and validate end-to-end against a live Koishi instance running `@koishijs/plugin-server-satori` (WS `IDENTIFY`/`READY`, `SelfInfo` refresh, text/mention/reply/image send & receive, `message.delete`, `satori.message.update`, `satori.reaction.create/delete`, and WS reconnect with `sn`).
4. Rollback: Since no existing database schema is altered and `satori.v1` is opt-in per `bots.<id>`, rolling back only requires restoring the previous `obcx_core` / actor binaries and removing any `satori.v1` bot tables from config.
