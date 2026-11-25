# Tasks

## 1. Database Binary Storage (`DbBlob`)

- [x] 1.1 Add `DbBlob = std::vector<std::uint8_t>` to `DbValue` in `include/core/infrastructure/db_manager.hpp` and implement `sqlite3_bind_blob` / `SQLITE_BLOB` handling (including empty BLOB preservation) in `src/core/infrastructure/db_manager.cpp`; verify core builds cleanly and an isolated `/tmp` SQLite round-trip confirms empty and arbitrary-byte BLOBs survive untouched.

## 2. Core Closed `std::variant` Platform IDs & Media Types

- [x] 2.1 Replace `OpaqueId<Tag>`, `encode_opaque`/`decode_opaque`, and string `SurfaceId` on `BotInstallationRef` with `Platform` enum (`OneBot11`, `Telegram`) and strongly typed `OneBot*` / `Telegram*` `ConversationId`, `UserId`, `MessageId`, `MediaId` (4 OneBot variants + `TelegramMediaId`), `MediaIdentityId`, and `MediaGroupId` structs in `include/core/bot/{bot_ids,ids,references,bot_media,bot_events}.hpp`; verify validation rejects cross-platform mismatches and non-sticker emojis.
- [x] 2.2 Remove `NativeReferenceCodec` and update core runtime components (`src/core/bot/*`, `src/core/runtime/*`, `src/core/command/*`) plus binary/CBOR codecs for `MessageReceived` and scoped references; verify `obcx_generic_runtime` builds cleanly with zero `obcx1:` codec references remaining.
- [x] 2.3 Bump the SDK/ABI compatibility gate so stale actor `.so` builds are rejected at load time, and update installed SDK headers/exports in `src/CMakeLists.txt`; verify `obcx_core` compiles and exports the updated SDK cleanly.

## 3. OneBot11 and Telegram Platform Adapters

- [x] 3.1 Migrate `src/onebot11/bot/*` and `include/onebot11/bot/*` to construct and consume `OneBotConversationId`, `OneBotUserId`, `OneBotMessageId`, and `OneBotMediaId` (storing raw 16-byte UUID arrays in `OneBotReceivedReceiptId`), removing `QqNativeReferenceCodec` and `user_identity_view` string unpacking; verify `obcx_onebot11_runtime_objects` compiles cleanly.
- [x] 3.2 Migrate `src/telegram/bot/*` and `include/telegram/bot/*` to construct and consume `TelegramConversationId`, `TelegramUserId`, `TelegramMessageId`, `TelegramMediaId`, `TelegramFileUniqueId`, and `TelegramAlbumId`, removing `TelegramReferenceCodec` ID encoding; verify `obcx_telegram_runtime_objects` and `obcx_core` link cleanly.

## 4. Unified Single-Table Message Store (Schema v6)

- [x] 4.1 Implement schema-6 unified `message_store_messages` (with integer `platform`, `chat_kind`, `chat_id`, `topic_id`, `group_id`, `native_message_id`, `sender_user_id`, and `payload BLOB`) and `message_store_users` in `local_actor/obcx-message-store/src/message_store_actor.cpp`, including the `(platform, group_id, native_message_id)` and `(platform, id)` secondary indexes and strict schema-5 rejection at startup; verify `message_store_actor` builds cleanly and `EXPLAIN QUERY PLAN` on a `/tmp` DB uses `message_store_messages_platform_group_msg`.
- [x] 4.2 Update `MessageStored` wire schema 3 and compact integer-keyed CBOR payload encode/decode with column-to-payload consistency validation in `local_actor/obcx-message-store`; verify an isolated `/tmp` round-trip reproduces both OneBot11 and Telegram `MessageReceived` events losslessly and confirms significant row-size reduction.

## 5. Bridge Ledger Binary Storage & Remaining Actors

- [x] 5.1 Migrate `local_actor/obcx-message-bridge` delivery ledger (`src/bridge_delivery_ledger.inc` and schema-6 tables) from `bytes_hex` JSON text to native `DbBlob` binary columns and update all OneBot/Telegram forwarders and delivery handlers to the new typed IDs; verify `message_bridge` actor builds cleanly against the staged SDK and rejects schema-5 ledgers at startup.
- [x] 5.2 Migrate `local_actor/obcx-persona` gateway (`source_reader.cpp`, `renderer.cpp`, `message_view.cpp`, `bridge_client.cpp`) to query unified `message_store_messages` via `(platform, id)` and `(platform, group_id, native_message_id)` and emit compact text IDs (`ob11:u:...`, `ob11:m:...`, `tg:u:...`, `tg:m:...`), and update Persona brain (`brain/src/*`, `docs/protocol.md`, `README.md`) to accept the short ID format; verify `persona_actor` builds and `npm --prefix brain run check && npm --prefix brain run build` passes.
- [x] 5.3 Update remaining maintained actors (`local_actor/obcx-exhentai-fetch`, `local_actor/chat_llm`, `local_actor/obcx-actor-template`) to the new `Platform` enum and `OneBot*`/`Telegram*` `variant` IDs; verify all 6 actors build cleanly against the staged SDK.

## 6. Offline Conversion Tool & End-to-End Verification

- [x] 6.1 Implement the standalone offline conversion utility converting copies of schema-5 `bridge_bot.db` (`message_store_qq_messages` / `message_store_telegram_messages` → unified `message_store_messages`, `bridge_delivery_*` `bytes_hex` → native `BLOB`), `brain.sqlite` durable `obcx1:` references, and `brain.toml` `excluded_user_ids` with pre-migration backups, row-count/decode/integrity verification, and `VACUUM`; verify end-to-end on a disposable `/tmp` copy of the live databases and report before/after file sizes.
- [x] 6.2 Run isolated integration verification across `message_store`, `message_bridge`, and `persona` (gateway + brain) on converted `/tmp` fixtures covering OneBot11 group messages, Telegram topic messages, replies, media receipts, and `view_message`; confirm all flows succeed with zero live-group writes and run `treefmt` check across touched repositories.
