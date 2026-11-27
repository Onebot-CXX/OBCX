# current-only-bot-sdk Specification

## Purpose
Define the current-only SDK/consumer boundary, typed persistence and explicit
offline transition without runtime historical import or renewed authority.

## Requirements

### Requirement: Current-only SDK contracts
The maintained SDK SHALL expose current typed bot contracts, not obsolete
group/private/topic messaging DTOs, MessagingClient, generic legacy reference
conversion, archive restoration, compatibility projections or historical media
imports. Current platform operations and private protocol implementation SHALL
remain separate from retired public DTO support.

#### Scenario: Consumer uses an obsolete contract
- **WHEN** source includes a retired SDK header or names a retired DTO/service
- **THEN** the contract is unavailable rather than adapted through an alias

### Requirement: Current consumers use current evidence
Message/reply/media/command/display/update processing SHALL consume current
typed source/reference evidence without historical decoding under a new name.
Ordinary behavior SHALL remain supported through current contracts. Explicit
native QQ profile/member selectors SHALL be installation-scoped query intent,
not reference-import authority; validated provider results supply user facts.
QQ/TG display views SHALL consume current scoped UserRefs only.

#### Scenario: Current message is processed
- **WHEN** a current message reaches a maintained consumer
- **THEN** processing uses its typed snapshot/context/observations rather than reconstructing an archive

#### Scenario: Native user input is queried
- **WHEN** an approved QQ query supplies a scoped native user selector
- **THEN** invalid/cross-installation input is rejected and only a matching validated provider response supplies the typed result

### Requirement: Store persists only current typed messages
Store schema 6 SHALL persist unified typed `MessageReceived` snapshots in the single `message_store_messages` table using integer platform/chat/message/sender lookup columns and compact binary `payload` BLOBs, not per-platform JSON tables, hex `obcx1:` strings, raw/native event archives, or user-event snapshots. `MessageStored` wire schema 3 SHALL carry source identity and typed message. Readers SHALL reject
old/partial schemas without online import, table alteration or deletion. Named
specialized observations MUST NOT hide a whole event. Structural persistence
SHALL NOT renew live media/read/reply authority.

#### Scenario: A current message is stored
- **WHEN** a normalized message is admitted to Store
- **THEN** its indexed integer columns and compact binary `payload` BLOB are stored in `message_store_messages` without hex `obcx1:` ID strings
- **AND** Bridge, Persona, and Chat consume that same unified schema

### Requirement: Historical owner support is retired
Bridge SHALL expose no old single-output mapping, historical retry/migration or
quarantine binding APIs. Retired configuration SHALL be rejected. Current
version rejection and native protocol handling SHALL NOT act as compatibility
imports. No runtime constructor SHALL automatically convert, clear or replay
unsupported persisted data.

#### Scenario: Operator supplies old configuration or data
- **WHEN** an unsupported representation is encountered
- **THEN** it is rejected without silent import, deletion, migration or replay

### Requirement: Bridge current ledger keeps typed evidence and actual topic facts
Bridge schema 6 SHALL retain scoped members, outputs, receipts, attempt/retry and command fences using native SQLite `BLOB` columns for versioned binary codecs instead of `bytes_hex` hexadecimal-in-JSON text wrappers, without legacy scalar source keys, old address records or native message-ID export. Policy/EditIntent codecs SHALL require generation 3 encoding typed `OneBot*`/`Telegram*` IDs.
Actual group/topic facts SHALL preserve topic 1 versus absent topic even when
canonical scope is equal. Publication schema 3 SHALL retain typed source/target/
outputs and optional quote anchors; unknown effects SHALL remain unknown.

#### Scenario: Retry route is selected
- **WHEN** a persisted zero-effect eligible attempt is considered under current configuration
- **THEN** exact source/target/pair and actual topic facts are checked from native binary `BLOB` records without hex decoding, old-key decoding, or target remapping

#### Scenario: Old ledger is presented
- **WHEN** a schema-5 `bytes_hex` ledger reaches schema-6 runtime startup
- **THEN** startup rejects it rather than converting it online

### Requirement: Offline conversion stays outside runtime authority
The standalone operator utility SHALL back up and convert copies before any
replacement, accept already-current namespaces without reconversion, and retain
row counts, receipts, retry payloads and command fences. It SHALL convert schema-5 per-platform `message_store_*` tables, schema-5 `bytes_hex` bridge ledgers, Persona durable `brain.sqlite` `obcx1:` references, and `brain.toml` `excluded_user_ids` to the new typed binary and short-text formats. Unsupported historical
rows MUST NOT become new admissions. It SHALL perform no provider operations,
media fetch, process start or restart. Writing/building the utility SHALL NOT be
reported as successful data migration or runtime acceptance.

#### Scenario: Explicit offline conversion is prepared
- **WHEN** the operator runs the stopped-writer conversion utility against schema-5 databases and Persona files
- **THEN** all paths/namespaces are explicit and original files remain unchanged until every candidate conversion, row-count check, integrity check, binding check, and `VACUUM` completes successfully

### Requirement: Isolated matching products
Core SHALL be built separately from the running process. Actor builds SHALL
use scripts/actor_build.py and a frozen matching installed SDK. SDK 2.7.0 source
floors and exact binary identities SHALL remain distinct from provider/runtime
acceptance; deployment and process restart require separate authorization.

#### Scenario: Actor is compiled after the SDK change
- **WHEN** maintained actor products are built
- **THEN** the helper verifies the frozen SDK and cannot transitively rebuild or replace the live core
