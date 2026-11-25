# Design

## Context

See `proposal.md` for motivation. Measurements on the live `bridge_bot.db` (3.9 GB) show two primary storage amplifiers:
1. `message_store_qq_messages` (565,961 rows, ~913 MiB payload) and `message_store_telegram_messages` (1,431 rows) store expanded JSON text snapshots and duplicate `obcx1:<tag>:<hex>` strings (~40% of table payload, averaging 7.3 IDs per row across indexed columns and JSON fields).
2. `bridge_deliveries`, `bridge_delivery_members`, `bridge_delivery_attempts`, and `bridge_delivery_outputs` (~1.3 GB payload across ~97k deliveries) serialize CBOR containing `obcx1:` strings and then hex-encode the CBOR bytes again into `{"bytes_hex":"..."}` text columns because `obcx::core::DbValue` lacks a `BLOB` alternative.

Because all supported platform runtimes (`obcx_onebot11_runtime_objects`, `obcx_telegram_runtime_objects`) are compiled and maintained in the core repository (`libobcx_core.so`), replacing string-erased `OpaqueId` with closed `std::variant` platform types eliminates both runtime codec overhead and storage bloat in one coherent architecture.

## Goals / Non-Goals

**Goals:**
- Replace `OpaqueId<Tag>` and `NativeReferenceCodec` with strongly typed, zero-hex, stack-friendly `OneBot*` and `Telegram*` `std::variant` ID types in `obcx::bot`.
- Replace string `SurfaceId` on `BotInstallationRef` with a closed `Platform` enum (`OneBot11`, `Telegram`).
- Model `OneBotMediaId` and `TelegramMediaId` with explicit typed variants/fields instead of 5-to-7-component string tuples.
- Add `DbBlob` (`std::vector<std::uint8_t>`) to `DbValue` and `SQLiteDbConnection`.
- Consolidate `message_store_<platform>_messages` into a single unified `message_store_messages` table (schema 6) with an integer `platform` enum, integer chat/group/message/sender keys, a `(platform, group_id, native_message_id)` secondary index, and a compact versioned binary `payload BLOB`.
- Eliminate `bytes_hex` double-hex JSON wrappers in `bridge_delivery_*` by storing binary codecs directly in SQLite `BLOB` columns.
- Shorten text-boundary IDs (Persona gateway↔brain IPC, TOML config) to compact prefixes (`ob11:...`, `tg:...`).
- Provide an explicit, stopped-writer offline conversion tool with backup, verification, and `VACUUM`.

**Non-Goals:**
- Supporting out-of-tree dynamic platform plugins without recompiling `libobcx_core.so`.
- Online/automatic schema-5-to-schema-6 database migration at actor startup.
- Changing OneBot11/Telegram upstream network wire protocols or adding nested-forward recursive expansion in this change (though `OneBotForwardRef` cleanly coexists with the new types).
- Rewriting `local_config/persona/brain.sqlite` LLM transcript blobs beyond remapping durable `obcx1:` ID references.

## Decisions

### 1. Closed `std::variant` Platform IDs (`OneBot*` and `Telegram*`)

All identity types in `include/core/bot/bot_ids.hpp` become closed `std::variant` value types with defaulted `<=>` comparisons and explicit `validate()` methods:

```cpp
namespace obcx::bot {

enum class Platform : std::uint8_t {
  OneBot11 = 1,
  Telegram = 2,
};

struct BotInstallationRef {
  Platform platform;
  std::string installation_id;
  void validate() const;
  auto operator<=>(const BotInstallationRef &) const = default;
};

// ===== OneBot =====
struct OneBotConversationId {
  enum class Kind : std::uint8_t { Private = 1, Group = 2 };
  Kind kind;
  std::int64_t id; // > 0
  auto operator<=>(const OneBotConversationId &) const = default;
};

struct OneBotUserId {
  std::int64_t id; // > 0
  auto operator<=>(const OneBotUserId &) const = default;
};

struct OneBotMessageId {
  std::int64_t id;
  auto operator<=>(const OneBotMessageId &) const = default;
};

// ===== Telegram =====
struct TelegramConversationId {
  enum class Kind : std::uint8_t { Private = 1, Group = 2, Channel = 3, Topic = 4 };
  Kind kind;
  std::int64_t chat_id;
  std::optional<std::int32_t> topic_id; // present (>= 2) iff Kind::Topic
  auto operator<=>(const TelegramConversationId &) const = default;
};

struct TelegramUserId {
  std::int64_t id; // > 0
  auto operator<=>(const TelegramUserId &) const = default;
};

struct TelegramMessageId {
  std::int32_t id; // > 0
  auto operator<=>(const TelegramMessageId &) const = default;
};

using ConversationId = std::variant<OneBotConversationId, TelegramConversationId>;
using UserId         = std::variant<OneBotUserId, TelegramUserId>;
using MessageId      = std::variant<OneBotMessageId, TelegramMessageId>;

} // namespace obcx::bot
```

**Rationale:**
- `UserId`, `MessageId`, and `ConversationId` become small stack values (8–24 bytes) with zero heap allocation and direct integer comparison.
- Eliminates `OpaqueId<Tag>`, `encode_opaque`/`decode_opaque`, `NativeReferenceCodec`, and platform unpack views like `user_identity_view()`.
- `ConversationRef::validate()`, `UserRef::validate()`, `MessageRef::validate()`, and `MediaRef::validate()` check `installation.platform` matches the active variant alternative (`index() == 0` for `OneBot11`, `index() == 1` for `Telegram`).
- **Alternatives considered:** Keeping `OpaqueId` with compact binary/base64url encoding (still duplicates platform dispatch logic and unpack helpers everywhere); `std::any` (fails cross-DSO `RTLD_LOCAL` reload safety, lacks `==`, and cannot deserialize in generic storage consumers).

### 2. Strongly Typed `MediaId`, `MediaIdentityId`, and `MediaGroupId`

```cpp
namespace obcx::bot {

enum class OneBotAttachmentKind : std::uint8_t {
  Image = 1,
  Video = 2,
  Record = 3,
  File = 4,
  FileId = 5,
};

struct OneBotReceivedReceiptId {
  enum class Kind : std::uint8_t {
    Image = 1,
    Record = 2,
    Video = 3,
    MarketFace = 4,
    File = 5,
    QueriedForwardImage = 6,
    QueriedForwardRecord = 7,
    QueriedForwardVideo = 8,
    QueriedForwardFile = 9,
  };
  Kind kind;
  std::array<std::uint8_t, 16> store_uuid;
  std::uint64_t sequence;
  std::array<std::uint8_t, 16> nonce_uuid;
  auto operator<=>(const OneBotReceivedReceiptId &) const = default;
};

struct OneBotAttachmentMediaId {
  OneBotAttachmentKind kind;
  OneBotConversationId conversation;
  std::int64_t message_id;
  std::uint32_t attachment_index;
  std::string locator;
  auto operator<=>(const OneBotAttachmentMediaId &) const = default;
};

struct OneBotForwardMediaId {
  OneBotAttachmentKind kind;
  OneBotConversationId conversation;
  std::int64_t message_id;
  std::string forward_token;
  std::uint32_t node_index;
  std::uint32_t attachment_index;
  std::string locator;
  auto operator<=>(const OneBotForwardMediaId &) const = default;
};

struct OneBotCatalogFaceMediaId {
  bool animated;
  std::string installation_id;
  std::uint32_t face_id;
  auto operator<=>(const OneBotCatalogFaceMediaId &) const = default;
};

using OneBotMediaId = std::variant<
    OneBotReceivedReceiptId,
    OneBotAttachmentMediaId,
    OneBotForwardMediaId,
    OneBotCatalogFaceMediaId>;

struct TelegramMediaId {
  enum class Kind : std::uint8_t {
    Photo = 1,
    Animation = 2,
    Video = 3,
    VideoNote = 4,
    Audio = 5,
    Voice = 6,
    Document = 7,
    StickerStatic = 8,
    StickerWebm = 9,
    StickerTgs = 10,
  };
  Kind kind;
  std::string file_id;
  std::optional<std::string> sticker_emoji; // allowed only for Sticker* kinds
  auto operator<=>(const TelegramMediaId &) const = default;
};

using MediaId = std::variant<OneBotMediaId, TelegramMediaId>;

struct TelegramFileUniqueId {
  std::string id;
  auto operator<=>(const TelegramFileUniqueId &) const = default;
};
struct TelegramAlbumId {
  std::string id;
  auto operator<=>(const TelegramAlbumId &) const = default;
};

using MediaIdentityId = std::variant<TelegramFileUniqueId>;
using MediaGroupId    = std::variant<TelegramAlbumId>;

} // namespace obcx::bot
```

**Rationale:**
- `OneBotReceivedReceiptId` stores the two UUIDs as fixed 16-byte arrays plus `uint64_t` sequence (41 bytes raw vs. 230+ bytes hex `obcx1:media:...`), completely eliminating colon-delimited UUID string formatting and regex/character parsing.
- Validation rules (bounds on `locator`, no URL schemes in `FileId`, `sticker_emoji` restricted to sticker kinds, canonical ranges) live directly on each struct's `validate()` method.

### 3. Native `DbBlob` in `DbManager` / `IDbConnection`

In `include/core/infrastructure/db_manager.hpp`:
```cpp
using DbBlob = std::vector<std::uint8_t>;
using DbValue = std::variant<std::nullptr_t, std::int64_t, double, std::string, DbBlob>;
```
In `src/core/infrastructure/db_manager.cpp`:
- `bind_value`: bind `DbBlob` via `sqlite3_bind_blob(stmt, index, ptr, static_cast<int>(size), SQLITE_TRANSIENT)` (passing a non-null dummy pointer when `size == 0` so SQLite stores an empty `BLOB`, never `NULL`).
- `column_value`: handle `SQLITE_BLOB` by copying `sqlite3_column_bytes` from `sqlite3_column_blob` into `DbBlob`.

### 4. Unified Single-Table Message Store (Schema v6)

Replace dynamic per-platform tables (`message_store_qq_messages`, `message_store_telegram_messages`, `message_store_platforms`) with a single unified `message_store_messages` table plus a tiny `message_store_bots` dictionary table (or direct `bot_id TEXT`) and unified `message_store_users`:

```sql
CREATE TABLE message_store_messages (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  platform INTEGER NOT NULL,          -- 1 = OneBot11, 2 = Telegram
  bot_id TEXT NOT NULL,               -- installation_id (e.g. "qq_bot", "telegram_bot")
  chat_kind INTEGER NOT NULL,         -- 1 = Private, 2 = Group, 3 = Channel, 4 = Topic
  chat_id INTEGER NOT NULL,           -- native group/private/chat numeric ID
  topic_id INTEGER NOT NULL DEFAULT 0,-- 0 when absent, >= 2 for Telegram topics
  group_id INTEGER NOT NULL DEFAULT 0,-- native group/channel chat_id (0 for private)
  native_message_id INTEGER NOT NULL, -- OneBotMessageId.id or TelegramMessageId.id
  sender_user_id INTEGER,             -- NULL when non-user/unknown sender
  sent_at_ms INTEGER,                 -- NULL when native sent_at absent
  received_at_ms INTEGER NOT NULL,
  created_at INTEGER NOT NULL,
  updated_at INTEGER NOT NULL,
  payload BLOB NOT NULL,              -- versioned compact binary (integer-keyed CBOR)
  UNIQUE(platform, bot_id, chat_kind, chat_id, topic_id, native_message_id)
);

-- Requested primary acceleration index for platform + group + message lookup
CREATE INDEX message_store_messages_platform_group_msg
  ON message_store_messages (platform, group_id, native_message_id);

-- Replay cursor scan per platform (used by Persona SourceReader)
CREATE INDEX message_store_messages_platform_id
  ON message_store_messages (platform, id);
```

And `message_store_users` similarly replaces `user_id TEXT` (`obcx1:user:...`) with `(platform INTEGER NOT NULL, bot_id TEXT NOT NULL, group_id INTEGER NOT NULL, user_id INTEGER NOT NULL, payload BLOB NOT NULL, updated_at INTEGER NOT NULL)`.

**Compact Binary `payload BLOB` Format:**
- Leading 1-byte format version (`0x01`) followed by integer-keyed CBOR map encoding only the per-message fields NOT already present in indexed columns:
  - `body` (blocks: rich text spans, received media, unsupported content)
  - `sender` (only when `ConversationSender` or `UnknownSender`, or sender profile metadata; `KnownUser` reconstructs `UserRef` directly from `(platform, bot_id, sender_user_id)`)
  - `reply` (optional `ReplyInfo` with integer target message ID + relation/availability/author)
  - `media_group` (optional `TelegramAlbumId`)
  - `observations` (typed `ReceivedObservation` list)
  - `context` (`observed_self` user ID integer, `sender_is_bot`, `sender_profile`, `edited_at`, `topic_root_reply`)
- Because `(platform, bot_id, chat_kind, chat_id, topic_id, native_message_id, sender_user_id, sent_at_ms, received_at_ms)` are stored once in native `INTEGER` columns instead of repeated 7+ times as 90-byte hex strings, estimated row size drops from ~1,650 B to ~200–350 B.

### 5. Bridge Delivery Ledger Native BLOB Storage (Schema v6)

In `local_actor/obcx-message-bridge/src/bridge_delivery_ledger.inc`:
- Replace `{"storage_format":1,"codec":"...","version":1,"bytes_hex":"..."}` text serialization with direct binary `BLOB` columns storing `[uint8 format=2][uint8 codec_id][uint16 version][raw_cbor_bytes]`.
- Internal CBOR serialization for `MessageRef`, `ConversationRef`, `UserRef`, `MediaRef`, `SendOutcome`, and `EditIntent` encodes the new integer/struct IDs directly instead of `obcx1:` hex strings.
- Eliminates the ~2x hex expansion plus the ~9x ID hex expansion (~1.3 GB → ~250–350 MiB).

### 6. Text Boundary Representation (Persona IPC & TOML Config)

At JSON/text boundaries where non-C++ consumers (Node.js `persona-brain`) or human operators read/write IDs:
- Format typed IDs with short canonical prefixes instead of `obcx1:` hex:
  - `OneBotUserId{3804037064}` ↔ `"ob11:u:3804037064"`
  - `OneBotMessageId{-1520530145}` ↔ `"ob11:m:-1520530145"`
  - `TelegramUserId{5212106225}` ↔ `"tg:u:5212106225"`
  - `TelegramMessageId{7715}` ↔ `"tg:m:7715"`
- Keep `scope_key` JSON array unchanged (`["qq","qq_bot","140320158",null]`) so existing Persona conversations in `brain.sqlite` keep their scope mapping without re-keying conversations.
- Update `local_actor/obcx-persona/gateway/src/source_reader.cpp` to query `message_store_messages` using `(platform, id)` for ordered streaming and `(platform, group_id, native_message_id)` for reply-author and `view_message` lookups.

## Risks / Trade-offs

- **[Risk] Broad C++ ABI break across core and all 6 actors** → Mitigation: Bump SDK/ABI generation gate so stale actor `.so` artifacts are rejected cleanly at load time rather than crashing; rebuild all maintained actors against the staged SDK and restart the main `obcx` process together.
- **[Risk] Offline conversion failure on 3.9 GB `bridge_bot.db` or `brain.sqlite`** → Mitigation: Operator utility works on copies, verifies row counts, round-trip decode checks, and SQLite `PRAGMA integrity_check` before atomic replacement, and keeps timestamped backups of originals.
- **[Risk] Adding a 3rd platform later requires updating core `std::variant` definitions and rebuilding actors** → Mitigation: Accepted explicitly by selecting closed `std::variant` (Option B), since all platform adapters live in the core repository.
- **[Risk] `group_id = 0` sentinel for private chats in `message_store_messages` index** → Mitigation: Uniqueness constraint includes `(platform, bot_id, chat_kind, chat_id, topic_id, native_message_id)`, and group lookups always filter `chat_kind IN (Group, Channel, Topic)` alongside `(platform, group_id, native_message_id)`.
- **[Risk] Persona durable documents (`SentHistoryDoc`, `FeedbackDoc`, `MemoryDoc`, `AddressedDoc`, `DrawDoc`) and `brain.toml` hold existing `obcx1:` user/message IDs** → Mitigation: Include deterministic offline `obcx1:` → short-ID conversion for `brain.sqlite` documents and `brain.toml` `excluded_user_ids` in the same migration utility.

## Migration Plan

1. **Build & Verify Offline**: Implement core types, `DbBlob`, binary codecs, unified schema-6 `message_store`, schema-6 `bridge` ledger, and updated actors; build core + all 6 actors against the frozen SDK and run isolated verification on disposable `/tmp` copies of real schema-5 databases.
2. **Stop Live Writers**: Stop `obcx` and `persona-brain` (`pnpm dev`).
3. **Backup & Convert Offline**:
   - Back up `bridge_bot.db`, `local_config/persona/brain.sqlite`, and `local_config/persona/brain.toml`.
   - Run the offline conversion utility to convert schema-5 `message_store_*` tables into unified schema-6 `message_store_messages` + `message_store_users`, convert `bridge_delivery_*` `bytes_hex` columns to native `BLOB`s, remap `obcx1:` IDs in `brain.sqlite` and `brain.toml`, verify row counts + integrity, and run `VACUUM`.
4. **Deploy & Restart**: Start the newly built `obcx` binary with rebuilt actors and restart `persona-brain`; verify incoming QQ/Telegram messages persist into `message_store_messages`, Persona consumes rows and resolves replies/views, and Bridge forwards cleanly.
5. **Rollback**: Stop services, restore the untouched pre-migration backup files (`bridge_bot.db`, `brain.sqlite`, `brain.toml`), and revert to the previous binary/actor build.
