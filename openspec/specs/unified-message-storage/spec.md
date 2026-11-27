# unified-message-storage Specification

## Purpose
Persist messages from all supported platforms in one unified SQLite table using integer platform and chat enumerations, native integer lookup keys, secondary indexing on `(platform, group_id, native_message_id)`, and compact binary payloads.

## Requirements

### Requirement: Messages persist in one unified table with a platform enum
Message store schema 6 SHALL persist inbound messages from all supported platforms in a single table (`message_store_messages`) rather than per-platform tables. Each row SHALL record an explicit integer `platform` enum (`1` for OneBot11, `2` for Telegram), `bot_id`, integer `chat_kind` enum, integer `chat_id`, optional integer `topic_id`, integer `group_id` (0 for non-group chats), integer `native_message_id`, optional integer `sender_user_id`, timestamps, and a binary `payload` BLOB.

#### Scenario: OneBot11 and Telegram messages share one table
- **WHEN** an OneBot11 group message and a Telegram supergroup topic message are persisted
- **THEN** both rows are written to `message_store_messages` distinguished by their integer `platform`, `chat_kind`, `chat_id`, and `topic_id` columns

#### Scenario: Platform enum rejects unknown values
- **WHEN** a stored row contains an unrecognized integer `platform` or `chat_kind` enum value
- **THEN** decoding fails explicitly instead of aliasing the row to an implemented platform

### Requirement: Secondary index accelerates scoped group message lookup
`message_store_messages` SHALL maintain a secondary index on `(platform, group_id, native_message_id)` for fast platform- and group-scoped lookup by native message ID, alongside a uniqueness constraint preventing duplicate admission of the same native message within one bot and conversation.

#### Scenario: Group message is looked up by platform, group, and message ID
- **WHEN** a consumer queries a reply target or viewed message using `(platform, group_id, native_message_id)`
- **THEN** SQLite resolves the lookup via the secondary index without scanning unrelated groups or platforms

#### Scenario: Duplicate native message is re-delivered for the same conversation
- **WHEN** the same `(platform, bot_id, chat_kind, chat_id, topic_id, native_message_id)` arrives again
- **THEN** the table uniqueness constraint updates or deduplicates the existing row rather than inserting a duplicate

### Requirement: Stored message payloads use compact versioned binary encoding
The `payload` column SHALL store a versioned compact binary representation of the message body, reply reference, observations, media references, and context without repeating `platform`, `installation_id`, or hex-encoded `obcx1:` strings. Decoders SHALL verify agreement between indexed columns and decoded fields.

#### Scenario: Stored row round-trips into a typed MessageReceived
- **WHEN** a stored message row is loaded from `message_store_messages`
- **THEN** the reader reconstructs the full typed `MessageReceived` combining indexed columns and `payload` BLOB, and rejects any mismatch between indexed keys and decoded fields

#### Scenario: Legacy schema-5 per-platform tables are detected at runtime
- **WHEN** the message store starts against a database still at schema 5
- **THEN** runtime startup fails with an explicit schema-version error requiring offline migration rather than altering or dropping tables online
