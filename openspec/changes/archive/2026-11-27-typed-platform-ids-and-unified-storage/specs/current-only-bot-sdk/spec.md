# Spec Delta

## MODIFIED Requirements

### Requirement: Store persists only current typed messages
Store schema 6 SHALL persist unified typed `MessageReceived` snapshots in the single `message_store_messages` table using integer platform/chat/message/sender lookup columns and compact binary `payload` BLOBs, not per-platform JSON tables or hex `obcx1:` strings. `MessageStored` wire schema 3 SHALL carry source identity and typed message. Readers SHALL reject old/partial schemas without online import, table alteration, or deletion. Structural persistence SHALL NOT renew live media/read/reply authority.

#### Scenario: A current message is stored
- **WHEN** a normalized message is admitted to Store
- **THEN** its indexed integer columns and compact binary `payload` BLOB are stored in `message_store_messages` without hex `obcx1:` ID strings
- **AND** Bridge, Persona, and Chat consume that same unified schema

### Requirement: Bridge current ledger keeps typed evidence and actual topic facts
Bridge schema 6 SHALL retain scoped members, outputs, receipts, attempt/retry, and command fences using native SQLite `BLOB` columns for versioned binary codecs instead of `bytes_hex` hexadecimal-in-JSON text wrappers. Policy/EditIntent codecs SHALL require generation 3 encoding typed `OneBot*`/`Telegram*` IDs. Actual group/topic facts SHALL preserve topic 1 versus absent topic even when canonical scope is equal. Publication schema 3 SHALL retain typed source/target/outputs and optional quote anchors; unknown effects SHALL remain unknown.

#### Scenario: Retry route is selected
- **WHEN** a persisted zero-effect eligible attempt is considered under current configuration
- **THEN** exact source/target/pair and actual topic facts are checked from native binary `BLOB` records without hex decoding or target remapping

#### Scenario: Old ledger is presented
- **WHEN** a schema-5 `bytes_hex` ledger reaches schema-6 runtime startup
- **THEN** startup rejects it rather than converting it online

### Requirement: Offline conversion stays outside runtime authority
The standalone operator utility SHALL back up and convert copies before any replacement, accept already-current namespaces without reconversion, and convert schema-5 per-platform `message_store_*` tables, schema-5 `bytes_hex` bridge ledgers, Persona durable `brain.sqlite` `obcx1:` references, and `brain.toml` `excluded_user_ids` to the new typed binary and short-text formats. Unsupported historical rows MUST NOT become new admissions. It SHALL perform no provider operations, media fetch, process start, or restart.

#### Scenario: Explicit offline conversion is prepared
- **WHEN** the operator runs the stopped-writer conversion utility against schema-5 databases and Persona files
- **THEN** original files remain unchanged until every candidate conversion, row-count check, integrity check, and `VACUUM` completes successfully
