#pragma once

#include "core/bot/bot_codec.hpp"
#include "core/bot/ids.hpp"

#include <array>
#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>

namespace obcx::bot {

struct OneBotConversationId {
  enum class Kind : std::uint8_t { Private = 1, Group = 2 };
  Kind kind;
  std::int64_t id;
  void validate() const {
    if ((kind != Kind::Private && kind != Kind::Group) || id <= 0)
      throw std::invalid_argument("invalid OneBot conversation ID");
  }
  auto operator<=>(const OneBotConversationId &) const = default;
};
struct OneBotUserId {
  std::int64_t id;
  void validate() const {
    if (id <= 0)
      throw std::invalid_argument("invalid OneBot user ID");
  }
  auto operator<=>(const OneBotUserId &) const = default;
};
struct OneBotMessageId {
  // OneBot11 message IDs occupy the full signed integer domain.
  std::int64_t id;
  void validate() const noexcept {}
  auto operator<=>(const OneBotMessageId &) const = default;
};

namespace detail {
inline constexpr std::int64_t telegram_max_id = (std::int64_t{1} << 52) - 1;
}

struct TelegramConversationId {
  enum class Kind : std::uint8_t {
    Private = 1,
    Group = 2,
    Channel = 3,
    Topic = 4
  };
  Kind kind;
  std::int64_t chat_id;
  std::optional<std::int32_t> topic_id;
  void validate() const {
    if (kind < Kind::Private || kind > Kind::Topic ||
        chat_id < -detail::telegram_max_id ||
        chat_id > detail::telegram_max_id || chat_id == 0 ||
        (chat_id > 0) != (kind == Kind::Private) ||
        (kind == Kind::Topic) != topic_id.has_value() ||
        (topic_id && *topic_id < 2))
      throw std::invalid_argument("invalid Telegram conversation ID");
  }
  auto operator<=>(const TelegramConversationId &) const = default;
};
struct TelegramUserId {
  std::int64_t id;
  void validate() const {
    if (id <= 0 || id > detail::telegram_max_id)
      throw std::invalid_argument("invalid Telegram user ID");
  }
  auto operator<=>(const TelegramUserId &) const = default;
};
struct TelegramMessageId {
  std::int32_t id;
  void validate() const {
    if (id <= 0)
      throw std::invalid_argument("invalid Telegram message ID");
  }
  auto operator<=>(const TelegramMessageId &) const = default;
};

using ConversationId =
    std::variant<OneBotConversationId, TelegramConversationId>;
using UserId = std::variant<OneBotUserId, TelegramUserId>;
using MessageId = std::variant<OneBotMessageId, TelegramMessageId>;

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
  void validate() const {
    if (kind < Kind::Image || kind > Kind::QueriedForwardFile || sequence == 0)
      throw std::invalid_argument("invalid OneBot media receipt ID");
  }
  auto operator<=>(const OneBotReceivedReceiptId &) const = default;
};

namespace detail {
inline void validate_native_identifier(std::string_view value,
                                       std::string_view field,
                                       std::size_t maximum) {
  validate_identifier(value, field, maximum);
  validate_utf8(value);
}

inline void validate_onebot_locator(OneBotAttachmentKind kind,
                                    std::string_view locator) {
  if (kind < OneBotAttachmentKind::Image || kind > OneBotAttachmentKind::FileId)
    throw std::invalid_argument("invalid OneBot attachment kind");
  if (kind == OneBotAttachmentKind::FileId) {
    validate_native_identifier(locator, "OneBot file ID", 1024);
    constexpr std::string_view letters =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    constexpr std::string_view scheme_chars =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-.";
    const auto colon = locator.find(':');
    const bool has_scheme =
        colon != std::string_view::npos && letters.contains(locator.front()) &&
        locator.substr(0, colon).find_first_not_of(scheme_chars) ==
            std::string_view::npos;
    if (has_scheme || locator.contains("://") || locator.starts_with("//"))
      throw std::invalid_argument("OneBot file ID is not a URL");
  } else {
    validate_native_identifier(locator, "OneBot media locator", 512);
    if (locator == "." || locator == ".." ||
        locator.find_first_of("/\\:?#&=%") != std::string_view::npos)
      throw std::invalid_argument(
          "OneBot media locator cannot be a path or URL");
  }
}

inline void validate_telegram_file_id(std::string_view id) {
  if (id.empty() || id.size() > 1024 ||
      id.find_first_not_of(
          "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") !=
          std::string_view::npos)
    throw std::invalid_argument("invalid Telegram file ID");
}
} // namespace detail

struct OneBotAttachmentMediaId {
  OneBotAttachmentKind kind;
  OneBotConversationId conversation;
  std::int64_t message_id;
  std::uint32_t attachment_index;
  std::string locator;
  void validate() const {
    conversation.validate();
    detail::validate_onebot_locator(kind, locator);
  }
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
  void validate() const {
    conversation.validate();
    detail::validate_onebot_locator(kind, locator);
    detail::validate_native_identifier(forward_token, "OneBot forward token",
                                       512);
  }
  auto operator<=>(const OneBotForwardMediaId &) const = default;
};
struct OneBotCatalogFaceMediaId {
  bool animated;
  std::string installation_id;
  std::uint32_t face_id;
  void validate() const {
    detail::validate_native_identifier(installation_id, "installation_id", 256);
  }
  auto operator<=>(const OneBotCatalogFaceMediaId &) const = default;
};
using OneBotMediaId =
    std::variant<OneBotReceivedReceiptId, OneBotAttachmentMediaId,
                 OneBotForwardMediaId, OneBotCatalogFaceMediaId>;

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
  std::optional<std::string> sticker_emoji;
  void validate() const {
    if (kind < Kind::Photo || kind > Kind::StickerTgs ||
        (sticker_emoji && kind < Kind::StickerStatic))
      throw std::invalid_argument(
          "invalid Telegram media kind or sticker emoji");
    detail::validate_telegram_file_id(file_id);
    if (sticker_emoji)
      detail::validate_native_identifier(*sticker_emoji, "sticker emoji", 128);
  }
  auto operator<=>(const TelegramMediaId &) const = default;
};
using MediaId = std::variant<OneBotMediaId, TelegramMediaId>;

struct TelegramFileUniqueId {
  std::string id;
  void validate() const { detail::validate_telegram_file_id(id); }
  auto operator<=>(const TelegramFileUniqueId &) const = default;
};
struct TelegramAlbumId {
  std::string id;
  void validate() const {
    detail::validate_native_identifier(id, "Telegram album", 128);
  }
  auto operator<=>(const TelegramAlbumId &) const = default;
};
using MediaIdentityId = std::variant<TelegramFileUniqueId>;
using MediaGroupId = std::variant<TelegramAlbumId>;

OBCX_BOT_FIELDS(OneBotConversationId, OBCX_BOT_FIELD(kind), OBCX_BOT_FIELD(id));
OBCX_BOT_FIELDS(OneBotUserId, OBCX_BOT_FIELD(id));
OBCX_BOT_FIELDS(OneBotMessageId, OBCX_BOT_FIELD(id));
OBCX_BOT_FIELDS(TelegramConversationId, OBCX_BOT_FIELD(kind),
                OBCX_BOT_FIELD(chat_id), OBCX_BOT_FIELD(topic_id));
OBCX_BOT_FIELDS(TelegramUserId, OBCX_BOT_FIELD(id));
OBCX_BOT_FIELDS(TelegramMessageId, OBCX_BOT_FIELD(id));
OBCX_BOT_FIELDS(OneBotReceivedReceiptId, OBCX_BOT_FIELD(kind),
                OBCX_BOT_FIELD(store_uuid), OBCX_BOT_FIELD(sequence),
                OBCX_BOT_FIELD(nonce_uuid));
OBCX_BOT_FIELDS(OneBotAttachmentMediaId, OBCX_BOT_FIELD(kind),
                OBCX_BOT_FIELD(conversation), OBCX_BOT_FIELD(message_id),
                OBCX_BOT_FIELD(attachment_index), OBCX_BOT_FIELD(locator));
OBCX_BOT_FIELDS(OneBotForwardMediaId, OBCX_BOT_FIELD(kind),
                OBCX_BOT_FIELD(conversation), OBCX_BOT_FIELD(message_id),
                OBCX_BOT_FIELD(forward_token), OBCX_BOT_FIELD(node_index),
                OBCX_BOT_FIELD(attachment_index), OBCX_BOT_FIELD(locator));
OBCX_BOT_FIELDS(OneBotCatalogFaceMediaId, OBCX_BOT_FIELD(animated),
                OBCX_BOT_FIELD(installation_id), OBCX_BOT_FIELD(face_id));
OBCX_BOT_FIELDS(TelegramMediaId, OBCX_BOT_FIELD(kind), OBCX_BOT_FIELD(file_id),
                OBCX_BOT_FIELD(sticker_emoji));
OBCX_BOT_FIELDS(TelegramFileUniqueId, OBCX_BOT_FIELD(id));
OBCX_BOT_FIELDS(TelegramAlbumId, OBCX_BOT_FIELD(id));

namespace detail {
template <class T>
concept BotId = std::same_as<T, ConversationId> || std::same_as<T, UserId> ||
                std::same_as<T, MessageId> || std::same_as<T, OneBotMediaId> ||
                std::same_as<T, MediaId> || std::same_as<T, MediaIdentityId> ||
                std::same_as<T, MediaGroupId>;

template <BotId Id> void validate_scoped_id(Platform platform, const Id &id) {
  const auto expected = [](Platform value) -> std::size_t {
    if constexpr (std::same_as<Id, MediaIdentityId> ||
                  std::same_as<Id, MediaGroupId>)
      return value == Platform::Telegram ? 0U : std::variant_npos;
    else
      return value == Platform::OneBot11 ? 0U : 1U;
  }(platform);
  if (id.valueless_by_exception() || id.index() != expected)
    throw std::invalid_argument("ID does not match installation platform");
  const auto validate = [](const auto &value) { value.validate(); };
  std::visit(
      [&](const auto &value) {
        if constexpr (std::same_as<std::decay_t<decltype(value)>,
                                   OneBotMediaId>) {
          if (value.valueless_by_exception())
            throw std::invalid_argument("missing OneBot media ID");
          std::visit(validate, value);
        } else
          validate(value);
      },
      id);
}
} // namespace detail
} // namespace obcx::bot

NLOHMANN_JSON_NAMESPACE_BEGIN
template <obcx::bot::detail::BotId T> struct adl_serializer<T> {
  static void to_json(json &d, const T &id) {
    auto encoded = obcx::bot::detail::bot_encode(id);
    obcx::bot::detail::validate_bot_wire(encoded);
    d = std::move(encoded);
  }
  static auto from_json(const json &d) -> T {
    obcx::bot::detail::validate_bot_wire(d);
    return obcx::bot::detail::bot_decode<T>(d);
  }
  static void from_json(const json &d, T &id) { id = from_json(d); }
};
NLOHMANN_JSON_NAMESPACE_END
