# Spec Delta

## MODIFIED Requirements

### Requirement: Bot references are scoped to an implemented installation
The contract SHALL identify configured bots by `BotInstallationRef{platform, installation_id}` using the closed `Platform` enum (`OneBot11`, `Telegram`, `Satori`) and the matching registered surface (`onebot11.qq`, `telegram.bot_api`, or `satori.v1`), never an alias to `qq.official`. `ConversationId`, `UserId`, `MessageId`, `MediaId`, `MediaIdentityId`, and `MediaGroupId` SHALL be closed `std::variant` value types holding explicit `OneBot*`, `Telegram*`, and (for `ConversationId`, `UserId`, `MessageId`, and `MediaId`) `Satori*` structs rather than hex-encoded `OpaqueId` strings or a `NativeReferenceCodec`. Scoped references (`ConversationRef`, `UserRef`, `MessageRef`, `MediaRef`) SHALL validate that their ID alternative matches `installation.platform`. `ConversationRef` SHALL carry complete kind/sub-conversation scope; `MessageRef` SHALL carry that reference and a separate `MessageId`. Ordinary callers MUST NOT assemble native topic/thread routes. Serialization SHALL bound and validate canonical, versioned, unambiguous scope.

#### Scenario: Equal ids belong to different installations
- **WHEN** two installations report equal native conversation, user or message IDs
- **THEN** their full scoped references identify different resources

#### Scenario: Group and private IDs have equal text
- **WHEN** a OneBot11 group and private user share the same positive 64-bit integer ID
- **THEN** their `OneBotConversationId` values differ by `Kind::Group` versus `Kind::Private` and cannot substitute for each other

#### Scenario: Telegram delete is represented
- **WHEN** Telegram message 42 in a particular chat/topic is deleted
- **THEN** the request supplies its full `ConversationRef` holding `TelegramConversationId` and a separate `TelegramMessageId{42}` without actor-side topic arguments or string splitting

#### Scenario: Current QQ adapter is referenced
- **WHEN** the implemented QQ-compatible adapter is targeted
- **THEN** the surface is `onebot11.qq`, `installation.platform` is `Platform::OneBot11`, all contained IDs use `OneBot*` alternatives, and no official QQ support is implied

#### Scenario: Two topics share one native chat
- **WHEN** different Telegram topics are observed in the same supergroup
- **THEN** their `TelegramConversationId` values preserve `Kind::Topic`, `chat_id`, and distinct `topic_id` fields without requiring string parsing

#### Scenario: Satori string identifiers are represented
- **WHEN** a Satori installation observes a direct or guild channel conversation, user, or message with non-numeric string IDs
- **THEN** `SatoriConversationId`, `SatoriUserId`, and `SatoriMessageId` preserve their bounded UTF-8 identifiers and `Kind::Direct` versus `Kind::Channel` scope without requiring numeric parsing

#### Scenario: Address components include delimiter-like data
- **WHEN** structured fields such as `installation_id`, `forward_token`, or media `locator` contain delimiter-like characters
- **THEN** typed struct storage and binary serialization remain unambiguous and collision-free

#### Scenario: Installation platform disagrees with ID variant
- **WHEN** a `ConversationRef`, `UserRef`, `MessageRef`, or `MediaRef` pairs one `Platform` enumerator with an ID alternative owned by a different platform (such as `Platform::Satori` with `OneBotUserId` or `Platform::OneBot11` with `TelegramUserId`)
- **THEN** validation rejects the reference before provider I/O

### Requirement: Media identifiers are strongly typed per platform
`OneBotMediaId` SHALL be a closed variant of four explicit types: `OneBotReceivedReceiptId` (raw 16-byte store UUID, 64-bit sequence, 16-byte nonce UUID, and receipt kind), `OneBotAttachmentMediaId` (ordinary message attachment), `OneBotForwardMediaId` (forwarded node attachment), and `OneBotCatalogFaceMediaId` (catalog face). `TelegramMediaId` SHALL hold an explicit media kind enum, `file_id`, and optional `sticker_emoji` restricted to sticker kinds. `SatoriMediaId` SHALL hold an explicit Satori media kind enum (`Image`, `Audio`, `Video`, `File`) and installation-scoped receipt identity (`store_uuid`, `sequence`, `nonce_uuid`) rather than raw caller-supplied URLs.

#### Scenario: OneBot11 received receipt avoids string parsing
- **WHEN** an inbound OneBot11 media receipt is minted, compared, or serialized to binary storage
- **THEN** it uses the structured `OneBotReceivedReceiptId` binary fields directly without colon-delimited UUID strings or hex `obcx1:` wrappers

#### Scenario: Non-sticker Telegram media supplies a sticker emoji
- **WHEN** a `TelegramMediaId` with `Kind::Photo` carries a non-null `sticker_emoji`
- **THEN** validation rejects the media identifier

#### Scenario: Satori received receipt is strongly typed
- **WHEN** an inbound Satori image, audio, video, or file element is normalized
- **THEN** its `MediaRef` carries a `SatoriMediaId` with explicit media kind and binary receipt fields without exporting raw provider URLs as authority

### Requirement: The first operation set is closed to current QQ and Telegram calls
The common production contract SHALL admit registered `message.send`, `message.delete`, `bot.self.get`, `member.get`, `message.reply.resolve`, `media.read`, and `bot.capabilities.get` across the implemented surfaces (`onebot11.qq`, `telegram.bot_api`, and `satori.v1`), plus explicitly reviewed separately namespaced provider extensions. Implementations SHALL remain endpoint-local/capability-dependent. Old group/private messaging facades and ordinary native topic sends SHALL NOT be exposed. Portable arbitrary-user/history/contact/moderation/reaction/poll/membership/request/credential APIs and unsupported platforms remain outside the common set. Extensions MUST NOT enable arbitrary native dispatch.

#### Scenario: Current actor operation is represented
- **WHEN** an actor needs an approved common operation or retained extension
- **THEN** it constructs the typed request without a live bot or arbitrary provider method

#### Scenario: Private text reply is requested
- **WHEN** a command replies to an exact private conversation
- **THEN** it uses SendMessageRequest and MessageRef just as group processing does

#### Scenario: Unused legacy method is requested
- **WHEN** an unregistered action or native method is submitted
- **THEN** dispatch rejects it before I/O without raw-dispatch fallback

#### Scenario: Another platform is considered
- **WHEN** an unregistered surface is targeted
- **THEN** validation rejects it rather than aliasing it to an implemented platform

#### Scenario: Self query is requested
- **WHEN** get_self targets any implemented platform (`onebot11.qq`, `telegram.bot_api`, or `satori.v1`)
- **THEN** bot.self.get returns shared cache-only SelfInfo or explicit unavailability

### Requirement: The installed SDK includes its matching core
The installed SDK SHALL include its matching imported core, transitively linked by common/platform SDK targets (`bot_common_sdk`, `bot_onebot11_sdk`, `bot_telegram_sdk`, and `bot_satori_sdk`). Platform implementations remain in core, not new implementation libraries/plugins. Public headers MUST NOT expose private codecs, registries or transports. Isolated actor builds SHALL consume a frozen SDK without rebuilding/replacing the live core.

#### Scenario: Consumer selects a platform SDK target
- **WHEN** the installed OneBot, Telegram, or Satori SDK target is linked
- **THEN** its closure includes matching imported core without manual core linkage or a standalone platform implementation library
