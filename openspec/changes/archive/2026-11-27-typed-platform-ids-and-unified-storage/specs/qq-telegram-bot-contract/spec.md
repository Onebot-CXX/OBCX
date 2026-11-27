# Spec Delta

## MODIFIED Requirements

### Requirement: Bot references are scoped to an implemented installation
The contract SHALL identify configured bots by `BotInstallationRef{platform, installation_id}` using the closed `Platform` enum (`OneBot11`, `Telegram`), never an alias to `qq.official`. `ConversationId`, `UserId`, `MessageId`, `MediaId`, `MediaIdentityId`, and `MediaGroupId` SHALL be closed `std::variant` value types holding explicit `OneBot*` and `Telegram*` structs rather than hex-encoded `OpaqueId` strings or a `NativeReferenceCodec`. Scoped references (`ConversationRef`, `UserRef`, `MessageRef`, `MediaRef`) SHALL validate that their ID alternative matches `installation.platform`.

#### Scenario: Equal ids belong to different installations
- **WHEN** two installations report equal native conversation, user, or message IDs
- **THEN** their full scoped references identify different resources

#### Scenario: Group and private IDs have equal text
- **WHEN** an OneBot11 group and private user share the same positive 64-bit integer ID
- **THEN** their `OneBotConversationId` values differ by `Kind::Group` versus `Kind::Private` and cannot substitute for each other

#### Scenario: Telegram delete is represented
- **WHEN** Telegram message 42 in a particular chat or topic is deleted
- **THEN** the request supplies its full `ConversationRef` holding `TelegramConversationId` and a separate `TelegramMessageId{42}` without actor-side string splitting

#### Scenario: Current QQ adapter is referenced
- **WHEN** the implemented OneBot11 adapter is targeted
- **THEN** `installation.platform` is `Platform::OneBot11`, all contained IDs use `OneBot*` alternatives, and no official QQ support is implied

#### Scenario: Two topics share one native chat
- **WHEN** different Telegram topics are observed in the same supergroup
- **THEN** their `TelegramConversationId` values preserve `Kind::Topic`, `chat_id`, and distinct `topic_id` fields without requiring string parsing

#### Scenario: Address components include delimiter-like data
- **WHEN** structured fields such as `installation_id`, `forward_token`, or media `locator` contain delimiter-like characters
- **THEN** typed struct storage and binary serialization remain unambiguous and collision-free

#### Scenario: Installation platform disagrees with ID variant
- **WHEN** a `ConversationRef`, `UserRef`, `MessageRef`, or `MediaRef` pairs `Platform::OneBot11` with a `Telegram*` ID (or vice versa)
- **THEN** validation rejects the reference before provider I/O

## ADDED Requirements

### Requirement: Media identifiers are strongly typed per platform
`OneBotMediaId` SHALL be a closed variant of four explicit types: `OneBotReceivedReceiptId` (raw 16-byte store UUID, 64-bit sequence, 16-byte nonce UUID, and receipt kind), `OneBotAttachmentMediaId` (ordinary message attachment), `OneBotForwardMediaId` (forwarded node attachment), and `OneBotCatalogFaceMediaId` (catalog face). `TelegramMediaId` SHALL hold an explicit media kind enum, `file_id`, and optional `sticker_emoji` restricted to sticker kinds.

#### Scenario: OneBot11 received receipt avoids string parsing
- **WHEN** an inbound OneBot11 media receipt is minted, compared, or serialized to binary storage
- **THEN** it uses the structured `OneBotReceivedReceiptId` binary fields directly without colon-delimited UUID strings or hex `obcx1:` wrappers

#### Scenario: Non-sticker Telegram media supplies a sticker emoji
- **WHEN** a `TelegramMediaId` with `Kind::Photo` carries a non-null `sticker_emoji`
- **THEN** validation rejects the media identifier
