# Bot identities and scoped references

Ordinary actors persist and restore **whole SDK references**. Obtain them from
current typed events/results or resolve explicitly configured destinations with
`ConversationResolver`. Use SDK serializers rather than constructing a text ID,
registering a platform codec, or extracting a topic to append to a destination.

## Installation and ID types

`BotInstallationRef{platform, installation_id}` identifies a configured bot.
`Platform` is a closed enum: `Platform::OneBot11` (1) and `Platform::Telegram`
(2). `installation_id` is a nonempty UTF-8 identifier of at most 256 bytes,
without ASCII control characters. The surface names `onebot11.qq` and
`telegram.bot_api` are used at the configuration boundary, not stored as the
platform field of the reference. OneBot11 does not imply official QQ support.

The SDK uses closed `std::variant` values, not strings containing native tuples:

| SDK ID | OneBot11 alternative | Telegram alternative |
| --- | --- | --- |
| `ConversationId` | `OneBotConversationId` | `TelegramConversationId` |
| `UserId` | `OneBotUserId` | `TelegramUserId` |
| `MessageId` | `OneBotMessageId` | `TelegramMessageId` |
| `MediaId` | `OneBotMediaId` | `TelegramMediaId` |
| `MediaIdentityId` | — | `TelegramFileUniqueId` |
| `MediaGroupId` | — | `TelegramAlbumId` |

`ConversationRef`, `UserRef`, `MediaRef`, and `MediaIdentity` carry a
`BotInstallationRef`. `MessageRef` and `MediaGroupRef` carry a full
`ConversationRef`. Validation checks that the active ID alternative matches the
installation's platform and validates its fields. Equal native IDs in different
installations do not make equal references. Message IDs also need their full
conversation: copying an ID into a different conversation does not establish
that the message exists there or authorize a reply.

Implementation: [`ids.hpp`](../../include/core/bot/ids.hpp) defines `Platform`;
[`bot_ids.hpp`](../../include/core/bot/bot_ids.hpp) defines the ID alternatives;
[`references.hpp`](../../include/core/bot/references.hpp) and
[`bot_media.hpp`](../../include/core/bot/bot_media.hpp) define scoped references
and validation. `MediaGroupRef` is in
[`bot_events.hpp`](../../include/core/bot/bot_events.hpp).

## Native addressing

- **OneBot11:** `OneBotConversationId{kind, id}` uses `Kind::Private` or
  `Kind::Group` and a positive signed 64-bit ID. Group `123` and private `123`
  are different conversations. `OneBotUserId` is also positive signed 64-bit;
  `OneBotMessageId` uses the full signed 64-bit range.
- **Telegram:** `TelegramConversationId{kind, chat_id, topic_id}` uses
  `Kind::Private`, `Kind::Group`, `Kind::Channel`, or `Kind::Topic`. The chat ID
  has magnitude `1..2^52-1` and is positive only for private chats. A signed
  32-bit topic ID is present only for `Kind::Topic` and must be at least 2.
  `TelegramUserId` is in `1..2^52-1`; `TelegramMessageId` is in `1..INT32_MAX`.

Telegram supergroup ingress uses group scope for the main conversation,
including verified thread 1. Topics 2 and 3 in the same supergroup are distinct
scopes. Bridge preserves actual thread 1 versus absent thread as separate
route facts even when their canonical conversation scopes match. Use the whole
conversation from the event when replying; do not infer missing topic facts or
substitute main-group permissions for exact-topic permissions.

For example, the SDK JSON for a `MessageRef` to illustrative Telegram message
42 in topic 2 of chat `-100` is:

```json
{
  "conversation": {
    "installation": {"platform": 2, "installation_id": "tg-main"},
    "id": {"alternative": 1, "value": {"schema": 1, "kind": 4, "chat_id": -100, "topic_id": 2}}
  },
  "id": {"alternative": 1, "value": {"schema": 1, "id": 42}}
}
```

The variant discriminator is zero-based and is separate from the `Platform`
enum. This example illustrates the SDK serialization, not a storage layout for
all actors or a destination that actors should assemble from strings.

## Media IDs and authority

`OneBotMediaId` is itself a variant:

- `OneBotReceivedReceiptId`: receipt kind, two raw 16-byte UUIDs (store and
  nonce), and a 64-bit sequence.
- `OneBotAttachmentMediaId`: ordinary attachment in a native conversation and
  message, with kind, index, and locator.
- `OneBotForwardMediaId`: forwarded-node attachment, including the forward
  token, node index, and attachment index.
- `OneBotCatalogFaceMediaId`: animation flag, installation ID, and face ID. Its
  installation ID must match the enclosing `MediaRef`.

`TelegramMediaId` carries a media kind, a `file_id`, and an optional
`sticker_emoji` allowed only for sticker kinds. `MediaIdentity` is optional
comparison evidence, not a locator or read capability. Structural restoration
of a reference does not grant route availability, reply authority, or media
access; in particular, persisting a OneBot receipt does not retain the live
receipt entry or revive it after expiry or restart.

## Storage and migration

Message Store schema 6 uses unified tables with integer lookup columns and
binary payloads; `MessageStored` wire schema 3 is a separate boundary. Bridge
schema 6 stores versioned binary ledger records. These storage and wire
versions do not substitute for a matching installed SDK/core and actor build.

`obcx1:` is the retired schema-5 ID encoding; the runtime does not import or
rewrite old schemas at startup. Compact IDs such as `ob11:m:-12` and `tg:m:42`
are for Persona text boundaries, not replacements for scoped SDK references.
