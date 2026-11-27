#pragma once

#include "common/json_utils.hpp"
#include "core/bot/bot_events.hpp"
#include "core/bot/bot_messaging.hpp"

#include <initializer_list>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace obcx::core::events {

namespace detail {
// Check the effective output tree without copying its archive. Replaced fields
// count once; the original archive is separately preflighted before encoding.
inline void validate_archive_output(
    const common::json &payload, const common::json &message,
    std::initializer_list<std::pair<std::string_view, std::string_view>>
        source_fields) {
  if (!payload.is_object() && !payload.is_null())
    throw std::invalid_argument(
        "event archival payload must be an object or null");
  bot::detail::BotWireBudget budget;
  budget.nodes();
  if (payload.is_object()) {
    for (auto field = payload.begin(); field != payload.end(); ++field) {
      bool replaced = field.key() == "message";
      for (const auto &[key, value] : source_fields) {
        (void)value;
        replaced = replaced || field.key() == key;
      }
      if (!replaced) {
        budget.bytes(field.key().size());
        budget.inspect(field.value(), 1);
      }
    }
  }
  budget.bytes(std::string_view{"message"}.size());
  budget.inspect(message, 1);
  for (const auto &[key, value] : source_fields) {
    budget.bytes(key.size());
    budget.nodes();
    budget.bytes(value.size());
  }
}
} // namespace detail

struct RawMessageEvent {
  bot::MessageReceived message;
  // Explicit archival envelope fields; ordinary content is in message.
  common::json payload;
  using obcx_bot_json_factory = void;
  static auto from_json(const common::json &document) -> RawMessageEvent {
    bot::detail::validate_bot_wire(document);
    if (!document.is_object())
      throw std::invalid_argument("RawMessageEvent payload must be an object");
    return {document.at("message").get<bot::MessageReceived>(), document};
  }
};

inline void to_json(common::json &document, const RawMessageEvent &message) {
  bot::detail::validate_bot_wire(message.payload);
  common::json typed_message = message.message;
  detail::validate_archive_output(message.payload, typed_message, {});
  auto encoded = message.payload;
  encoded["message"] = std::move(typed_message);
  bot::detail::validate_bot_wire(encoded);
  document = std::move(encoded);
}

struct RawNoticeEvent {
  common::json payload = common::json::object();

  // Optional observation carried alongside, never instead of, the archive.
  // Absence is not proof that a message still exists; this grants no authority.
  [[nodiscard]] auto message_deleted() const
      -> std::optional<bot::MessageDeleted> {
    bot::detail::validate_bot_wire(payload);
    bot::detail::require_object(payload, "RawNoticeEvent");
    const auto value = payload.find("message_deleted");
    if (value == payload.end())
      return std::nullopt;
    return value->get<bot::MessageDeleted>();
  }
};

inline void from_json(const common::json &document, RawNoticeEvent &notice) {
  bot::detail::validate_bot_wire(document);
  if (!document.is_object()) {
    throw std::invalid_argument("RawNoticeEvent payload must be an object");
  }
  // Validate the optional typed value before copying the archival payload.
  if (document.contains("message_deleted"))
    (void)document.at("message_deleted").get<bot::MessageDeleted>();
  notice.payload = document;
}

inline void to_json(common::json &document, const RawNoticeEvent &notice) {
  (void)notice.message_deleted();
  document = notice.payload;
}

struct BotMessageSentEvent {
  common::json payload = common::json::object();
};

inline void from_json(const common::json &document,
                      BotMessageSentEvent &message_sent) {
  if (!document.is_object()) {
    throw std::invalid_argument(
        "BotMessageSentEvent payload must be an object");
  }
  message_sent.payload = document;
}

inline void to_json(common::json &document,
                    const BotMessageSentEvent &message_sent) {
  document = message_sent.payload;
}

struct BotSendConfirmedEvent {
  bot::SendConfirmation confirmation;
  using obcx_bot_json_factory = void;
  static auto from_json(const common::json &document) -> BotSendConfirmedEvent {
    bot::detail::validate_bot_wire(document);
    return {document.at("confirmation").get<bot::SendConfirmation>()};
  }
};

inline void to_json(common::json &document,
                    const BotSendConfirmedEvent &event) {
  common::json confirmation = event.confirmation;
  bot::detail::BotWireBudget budget;
  budget.nodes();
  budget.bytes(std::string_view{"confirmation"}.size());
  budget.inspect(confirmation, 1);
  auto encoded = common::json::object();
  encoded["confirmation"] = std::move(confirmation);
  bot::detail::validate_bot_wire(encoded);
  document = std::move(encoded);
}

struct RawHeartbeatEvent {
  common::json payload = common::json::object();
};

inline void from_json(const common::json &document,
                      RawHeartbeatEvent &heartbeat) {
  if (!document.is_object()) {
    throw std::invalid_argument("RawHeartbeatEvent payload must be an object");
  }
  heartbeat.payload = document;
}

inline void to_json(common::json &document,
                    const RawHeartbeatEvent &heartbeat) {
  document = heartbeat.payload;
}

} // namespace obcx::core::events

namespace obcx::message_store::events {

struct SourceMessageIdentity {
  std::string source_platform;
  std::string source_bot;
  std::string conversation_id;
  std::string message_id;

  static auto from_message(const bot::MessageRef &message)
      -> SourceMessageIdentity {
    message.validate();
    const auto &conversation = message.conversation;
    const auto native_message_id = std::visit(
        [](const auto &id) -> std::int64_t {
          if constexpr (std::same_as<std::decay_t<decltype(id)>,
                                     bot::SatoriMessageId>)
            throw std::invalid_argument(
                "message store does not support Satori IDs");
          else
            return id.id;
        },
        message.id);
    if (const auto *qq =
            std::get_if<bot::OneBotConversationId>(&conversation.id))
      return {"qq", conversation.installation.installation_id,
              (qq->kind == bot::OneBotConversationId::Kind::Group
                   ? "group:"
                   : "private:") +
                  std::to_string(qq->id),
              std::to_string(native_message_id)};
    const auto &telegram =
        std::get<bot::TelegramConversationId>(conversation.id);
    return {"telegram", conversation.installation.installation_id,
            "chat:" + std::to_string(telegram.chat_id),
            std::to_string(native_message_id)};
  }

  void validate(const bot::MessageReceived &message) const {
    if (*this != from_message(message.message))
      throw std::invalid_argument("MessageStored source identity mismatch");
  }

  auto operator==(const SourceMessageIdentity &) const -> bool = default;
};

struct MessageStored {
  SourceMessageIdentity source;
  bot::MessageReceived message;
  // Current typed notification wire snapshot, never a native event archive.
  common::json payload;

  static constexpr unsigned wire_schema = 3;
  using obcx_bot_json_factory = void;
  static auto from_json(const common::json &document) -> MessageStored {
    bot::detail::validate_bot_wire(document);
    bot::detail::require_only_keys(document, "MessageStored",
                                   {"schema", "source_platform", "source_bot",
                                    "conversation_id", "message_id",
                                    "message"});
    if (!document.at("schema").is_number_integer() ||
        document.at("schema") != wire_schema)
      throw std::invalid_argument("unsupported MessageStored schema");
    auto message = document.at("message").get<bot::MessageReceived>();
    if (message.context.kind.empty())
      throw std::invalid_argument(
          "MessageStored requires current source context");
    const auto &source_platform =
        document.at("source_platform").get_ref<const std::string &>();
    const auto &source_bot =
        document.at("source_bot").get_ref<const std::string &>();
    const auto &conversation_id =
        document.at("conversation_id").get_ref<const std::string &>();
    const auto &message_id =
        document.at("message_id").get_ref<const std::string &>();
    auto source = SourceMessageIdentity::from_message(message.message);
    if (source_platform != source.source_platform ||
        source_bot != source.source_bot ||
        conversation_id != source.conversation_id ||
        message_id != source.message_id)
      throw std::invalid_argument("MessageStored source identity mismatch");
    return {std::move(source), std::move(message), document};
  }
};

inline void to_json(common::json &document, const MessageStored &message) {
  message.source.validate(message.message);
  message.message.validate();
  if (message.message.context.kind.empty())
    throw std::invalid_argument(
        "MessageStored requires current source context");
  common::json encoded = {{"schema", MessageStored::wire_schema},
                          {"source_platform", message.source.source_platform},
                          {"source_bot", message.source.source_bot},
                          {"conversation_id", message.source.conversation_id},
                          {"message_id", message.source.message_id},
                          {"message", message.message}};
  bot::detail::validate_bot_wire(encoded);
  document = std::move(encoded);
}

} // namespace obcx::message_store::events
