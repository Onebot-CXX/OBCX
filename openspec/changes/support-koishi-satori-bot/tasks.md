# Tasks

## 1. Core Platform Contract & Command Availability Decoupling

- [x] 1.1 Extend `include/core/bot/ids.hpp`, `include/core/bot/bot_ids.hpp`, `include/core/bot/references.hpp`, `include/core/bot/self_info.hpp`, and `include/core/bot/bot_messaging.hpp` with `Platform::Satori`, surface `"satori.v1"`, bounded string-based `SatoriConversationId` / `SatoriUserId` / `SatoriMessageId` / `SatoriMediaId`, updated `validate_scoped_id` switch, and portable operation surface gates; verify `obcx_generic_runtime_objects` compiles cleanly.
- [x] 1.2 Add `supports_topics()` to `include/core/bot/platform_adapter.hpp` (overridden by OneBot11 as `false` and Telegram as `true`), remove hardcoded `"qq"`/`"telegram"` checks in `src/core/actor/command_availability.cpp` in favor of structural validation, and enforce `BotPlatformCatalog` + `PlatformAdapter::supports_topics()` in `src/core/runtime/command_scope_resolver.cpp`; verify `obcx_core` compiles and existing QQ/Telegram `--validate-config` checks succeed.
- [x] 1.3 Wire `obcx_satori_runtime_objects`, `bot_satori_sdk` (`obcx::bot_satori_sdk`), public header install rules, and `OBCX_ACTOR_ABI_GENERATION` bump (`3 -> 4`) in `src/CMakeLists.txt`, and register `satori::bot::register_recipes(*catalog)` in `include/app/builtin_bot_platforms.hpp`; verify CMake configure completes cleanly.

## 2. Satori v1 Protocol & Bounded Element Codec

- [x] 2.1 Implement bounded iterative Satori XML-like element parser and serializer in `include/satori/adapter/element_codec.hpp` and `src/satori/adapter/element_codec.cpp` supporting `text`, `at`, `quote`, `img`, `audio`, `video`, `file`, `br`, `a`, entity escaping, and deterministic degradation for unknown elements; verify compilation within `obcx_satori_runtime_objects`.
- [x] 2.2 Implement Satori v1 HTTP RPC request/response codecs, error-to-`BotOperationError` mapping, and WebSocket signal/event converters (`IDENTIFY`, `READY`, `PING`/`PONG`, `EVENT` for `message-created`, `message-deleted`, `message-updated`, `login-updated`) in `include/satori/adapter/` and `src/satori/adapter/`; verify compilation without warnings.

## 3. Configuration & Single-Account Per-Installation Transport

- [x] 3.1 Implement strict zero-default Satori connection parsing (`host`, `port`, `base_path`, `use_tls`, `access_token` secret reference, `satori_platform`, `self_id`, `connect_timeout_ms`, `action_timeout_ms`, `heartbeat_interval_ms`, `self_identity_refresh_interval_ms`) in `include/satori/bot/configuration.hpp` and `src/satori/bot/configuration.cpp`; verify `--validate-config` accepts a valid `satori.v1` + `satori` installation and rejects missing, unknown, or inline-secret keys.
- [x] 3.2 Implement per-installation `SatoriConnectionManager` in `include/satori/network/` and `src/satori/network/` combining WS `/v1/events` (`IDENTIFY` with `sn` resume, `READY` login verification, `PING`/`PONG` heartbeat, `(satori_platform, self_id)` event filtering, exponential-backoff reconnect) and HTTP RPC `POST {base_path}/v1/<resource>.<method>` (with `Authorization: Bearer`, `Satori-Platform`, `Satori-User-ID`, `upload.create` multipart upload via `BoundedFileReader`, and receipt-scoped inbound media download); verify compilation and clean shutdown path.

## 4. Bot Components, Operations & SDK Surface

- [x] 4.1 Implement Satori runtime components (`capability_ids.hpp`, `protocol.hpp/.cpp`, `transport.hpp/.cpp`, `event_ingress.hpp/.cpp`, `platform_adapter.hpp/.cpp`, `command_adapter.hpp/.cpp`, `recipe.hpp/.cpp`) and inbound media receipt store; verify recipe registration and `--validate-config` dry-run preparation with zero network I/O.
- [x] 4.2 Implement public Satori SDK headers (`actions.hpp`, `types.hpp`, `operations.hpp`, `client.hpp`) and `SatoriOperationsComponent` (`operation_definitions.hpp`, `operation_component.hpp`, `operations.cpp`) covering portable operations (`bot.message.send`, `bot.message.delete`, `bot.self.get`, `bot.member.get`, `bot.reply.resolve`, `bot.media.read`, `bot.capabilities.get`) and Satori extensions (`satori.user.get`, `satori.guild.get`, `satori.channel.get`, `satori.guild_member.get`, `satori.message.update`, `satori.reaction.create`, `satori.reaction.delete`), plus example configuration documentation; verify full `obcx_core` and main binary build succeeds.

## 5. Downstream Compatibility & End-to-End Verification

- [x] 5.1 Audit and update exhaustive `Platform` / `std::variant` switches and visitors across maintained `local_actor/` repositories (`obcx-message-store`, `obcx-message-bridge`, `obcx-persona`, `chat_llm`, `obcx-exhentai-fetch`) so they reject unsupported `Platform::Satori` cleanly without altering existing QQ/Telegram schemas; verify all maintained actors build against the updated SDK.
- [ ] 5.2 Perform live end-to-end verification against a Koishi instance running `@koishijs/plugin-server-satori` covering WS `IDENTIFY`/`READY`, `SelfInfo` refresh, receiving/sending text, mentions, replies, and uploaded media, `message.delete`, `satori.message.update`, `satori.reaction.create/delete`, and WS reconnect with `sn`.

## Verification

- Ran `treefmt` from the repository root. The 20-worker build passed for `obcx_core`, `obcx`, `message_store_actor`, `bridge_actor`, `persona_actor`, and `exhentai_fetch_actor`. `scripts/actor_build.py` built `chat_llm` and its message-store dependency with 20 workers against a frozen ABI generation 4 SDK. Only the four public Satori bot headers were installed from the Satori module.
- `--validate-config` accepted Satori with both `/satori` and `/` base paths and `self_identity_refresh_interval_ms = 600000`. It also accepted OneBot11 over WebSocket and HTTP and Telegram over HTTP. Tracing showed no IP socket activity during validation.
- Satori validation rejected missing `self_id`, `satori_platform`, and `heartbeat_interval_ms`, an unknown connection key, `transport = "websocket"`, and an inline token (`inline_secret_rejected`). Diagnostics identified the configuration paths without exposing secret values. The temporary configs, mode-0600 secrets file, and logs were removed.
- `git diff --check` passed in the root and local actor repositories. No unit tests or commits were added, and no running service was touched.

Archive the change after live Koishi verification (5.2) and review are complete.
