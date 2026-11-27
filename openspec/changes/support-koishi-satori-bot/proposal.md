# Proposal

## Why

OBCX currently supports only `onebot11.qq` and `telegram.bot_api`, leaving Koishi deployments (and any Satori v1 compatible bot server) unable to connect to OBCX's capability-based bot runtime. Adding first-class Satori v1 support modeled on the existing OneBot11 and Telegram platform modules enables OBCX actors to operate against Koishi `@koishijs/plugin-server-satori` using the same typed, installation-scoped SDK and component runtime, while also removing the last hardcoded `"qq"`/`"telegram"` platform whitelist in command availability.

## What Changes

- **Add `Platform::Satori` and `satori.v1` surface**: Extend the closed `obcx::bot::Platform` enum, `SurfaceId` mapping (`satori.v1`), and closed `std::variant` typed IDs (`ConversationId`, `UserId`, `MessageId`, `MediaId`) with bounded string-based `Satori*` ID structs. **BREAKING** (adds a variant alternative to `ConversationId`, `UserId`, `MessageId`, `MediaId` and increments `OBCX_ACTOR_ABI_GENERATION`).
- **Add Satori v1 installation configuration and single-account connection model**: Support `surface = "satori.v1"` with `transport = "satori"` where each `bots.<installation_id>` owns one independent runtime and one independent WS + HTTP connection (no cross-installation connection multiplexing). Connection config explicitly requires `host`, `port`, `base_path`, `use_tls`, `access_token` (as `{ secret = "<name>" }`), `satori_platform`, `self_id`, `connect_timeout_ms`, `action_timeout_ms`, `heartbeat_interval_ms`, and `self_identity_refresh_interval_ms` with zero defaults.
- **Implement the Satori v1 protocol, transport, and component recipe**:
  - Bounded Satori XML-like message element parser and serializer (`text`, `at`, `quote`, `img`, `audio`, `video`, `file`, `br`, `a`, plus controlled fallback for unknown elements).
  - Independent per-installation transport combining WebSocket `/v1/events` (`IDENTIFY`, `READY`, `PING`/`PONG`, `EVENT` filtered by `(satori_platform, self_id)`, reconnect with `sn`) and HTTP RPC `POST /v1/<resource>.<method>` (with `Authorization: Bearer <token>`, `Satori-Platform`, `Satori-User-ID`, and `upload.create` multipart upload).
  - Component recipe (`satori.protocol`, `satori.transport`, `satori.event-ingress`, `satori.operations`) implementing all common portable operations (`bot.message.send`, `bot.message.delete`, `bot.self.get`, `bot.member.get`, `bot.reply.resolve`, `bot.media.read`, `bot.capabilities.get`) plus first-party Satori extensions (`satori.user.get`, `satori.guild.get`, `satori.channel.get`, `satori.guild_member.get`, `satori.message.update`, `satori.reaction.create`, `satori.reaction.delete`).
  - Export `bot_satori_sdk` (`obcx::bot_satori_sdk`) alongside `bot_onebot11_sdk` and `bot_telegram_sdk`.
- **Decouple `command_availability` platform hardcoding**: Replace the hardcoded `"qq"` / `"telegram"` platform checks in `src/core/actor/command_availability.cpp` with platform-agnostic structural validation, delegating registered ingress-platform existence and topic-capability validation to `CommandScopeResolver` using `BotPlatformCatalog` and `PlatformAdapter`.
- **Preserve downstream actor compilation compatibility**: Update exhaustive `Platform` / `std::variant` switches and visitors in maintained `local_actor/` repositories only as needed so existing QQ/Telegram actor builds remain green (persisting Satori string IDs in `obcx-message-store` is explicitly deferred to a separate change).

## Capabilities

### New Capabilities
- `satori-v1-bot`: Satori v1 (Koishi) client protocol framing, bounded XML-like element codec, single-installation-per-account WS/HTTP transport, portable operation mapping, and Satori-namespaced extensions (`satori.*`).

### Modified Capabilities
- `qq-telegram-bot-contract`: Expand the closed `Platform` enum, typed ID variants, portable operation surface gates, and installed platform SDK targets to include `Platform::Satori` (`satori.v1`) and `bot_satori_sdk`.
- `bot-installation-configuration`: Add `satori.v1` with transport `satori` to the supported surface/transport matrix and define its closed, explicit, zero-default connection schema with secret-file-only `access_token`.
- `bot-component-runtime`: Add the `satori.v1` installation composition root (`satori.protocol`, `satori.transport`, `satori.event-ingress`, `satori.operations`) without cross-installation connection sharing.
- `actor-command-availability`: Remove hardcoded `"qq"` / `"telegram"` platform checks from pure structural scope validation and validate platform registration and topic support through `BotPlatformCatalog` and `PlatformAdapter`.

## Impact

- **Core headers & ABI**: `include/core/bot/ids.hpp`, `include/core/bot/bot_ids.hpp`, `include/core/bot/references.hpp`, `include/core/bot/self_info.hpp`, `include/core/bot/bot_messaging.hpp`, `include/core/bot/platform_adapter.hpp`, `include/app/builtin_bot_platforms.hpp`, `src/CMakeLists.txt` (`OBCX_ACTOR_ABI_GENERATION` bump).
- **Command availability & routing**: `src/core/actor/command_availability.cpp`, `src/core/runtime/command_scope_resolver.cpp`, and `PlatformAdapter` topic-support metadata across OneBot11, Telegram, and Satori.
- **New platform module**: `include/satori/` and `src/satori/` (`adapter/`, `network/`, `bot/`).
- **Downstream actors**: Compile-safety checks for `Platform` / `std::variant` exhaustiveness in `local_actor/` (no schema migration of `obcx-message-store` in this change).
