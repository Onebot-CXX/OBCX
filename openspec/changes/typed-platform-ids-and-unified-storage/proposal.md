# Proposal

## Why

The current `OpaqueId<Tag>` design encodes every conversation, user, message, and media identifier as a TLV+hex string (`obcx1:<tag>:...`) that duplicates platform surface strings and blows up to 85–230+ bytes per ID. Combined with JSON text snapshots in per-platform message tables and `bytes_hex` double-hex wrappers in `bridge_delivery_*` (caused by `DbValue` lacking `BLOB` support), the live `bridge_bot.db` has grown to 3.9 GB, with over 40% of `message_store_*` payload consumed by hex ID strings alone.

## What Changes

- **BREAKING**: Replace `OpaqueId<Tag>`, `encode_opaque`/`decode_opaque`, and `NativeReferenceCodec` in `core/bot` with closed, strongly typed `std::variant` platform IDs using `OneBot*` (`OneBotConversationId`, `OneBotUserId`, `OneBotMessageId`, `OneBotMediaId`) and `Telegram*` (`TelegramConversationId`, `TelegramUserId`, `TelegramMessageId`, `TelegramMediaId`, `TelegramFileUniqueId`, `TelegramAlbumId`) value structs.
- **BREAKING**: Replace string `SurfaceId` on `BotInstallationRef` with an explicit `Platform` enum (`OneBot11`, `Telegram`), removing redundant surface encoding from individual IDs while enforcing platform agreement between installation and variant alternative.
- **BREAKING**: Decompose `OneBotMediaId` into four explicit typed variants (`OneBotReceivedReceiptId`, `OneBotAttachmentMediaId`, `OneBotForwardMediaId`, `OneBotCatalogFaceMediaId`) instead of 5-to-7-component string tuples, and model `TelegramMediaId` with an explicit kind enum, `file_id`, and optional `sticker_emoji`.
- Add native binary `DbBlob` (`std::vector<std::uint8_t>`) support to `DbValue` and `SQLiteDbConnection` (`sqlite3_bind_blob` / `SQLITE_BLOB`).
- **BREAKING**: Consolidate per-platform `message_store_<platform>_messages` tables into a single unified `message_store_messages` table (schema v6) with an integer `platform` enum column, integer chat/message/sender columns, a `(platform, group_id, native_message_id)` secondary index, and a compact binary `payload BLOB` column.
- **BREAKING**: Replace `bytes_hex` JSON envelopes in `bridge_delivery_*` with native binary `BLOB` storage, and update text boundaries (such as Persona gateway↔brain IPC and TOML config) to use compact human-readable platform prefixes (`ob11:...` / `tg:...`).
- Provide an explicit offline conversion utility to migrate existing schema-v5 `bridge_bot.db`, `brain.sqlite` durable IDs, and `brain.toml` `excluded_user_ids` without silent runtime mutation.

## Capabilities

### New Capabilities
- `database-binary-storage`: Native binary `BLOB` value binding and retrieval in `DbValue` and `IDbConnection` so database consumers can persist compact binary payloads without hex-in-JSON wrappers.
- `unified-message-storage`: Single-table multi-platform message persistence with integer `platform` enum, integer lookup keys, `(platform, group_id, native_message_id)` secondary indexing, and compact binary message payloads.

### Modified Capabilities
- `qq-telegram-bot-contract`: Replace `OpaqueId<Tag>` and `NativeReferenceCodec` with closed `std::variant` `OneBot*` and `Telegram*` identity and media types plus enum `Platform` on `BotInstallationRef`.
- `current-only-bot-sdk`: Advance store persistence to unified schema v6, move bridge delivery ledgers from `bytes_hex` text to native `BLOB` columns, and extend explicit offline conversion to cover the transition.

## Impact

- **Core SDK & Platforms**: `include/core/bot/{bot_ids,ids,references,bot_media,bot_events,native_reference_codec}.hpp`, `include/core/infrastructure/db_manager.hpp`, `src/core/infrastructure/db_manager.cpp`, `src/core/bot/*`, `src/onebot11/bot/*`, `src/telegram/bot/*`.
- **Actors (SDK ABI update & rebuild required)**: `local_actor/obcx-message-store`, `local_actor/obcx-message-bridge`, `local_actor/obcx-persona` (gateway + brain), `local_actor/obcx-exhentai-fetch`, `local_actor/chat_llm`, `local_actor/obcx-actor-template`.
- **Deployment & Data**: Requires restarting the main `obcx` process (core ABI change) after running the offline migration tool on stopped databases (`bridge_bot.db`, `local_config/persona/brain.sqlite`, and `local_config/persona/brain.toml`).
