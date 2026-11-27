#include "satori/bot/platform_adapter.hpp"
#include "core/bot/reply_evidence.hpp"
#include "satori/bot/types.hpp"
#include <algorithm>

namespace obcx::satori::bot {
namespace {
using Kind = model::SatoriConversationId::Kind;
constexpr std::string_view message_key = "satori_message";
constexpr std::string_view deleted_key = "satori_deleted_message";
constexpr std::string_view updated_key = "satori_message_updated";

// Saturate the compatibility clock only. The typed observation keeps the
// original millisecond value even when system_clock uses nanoseconds.
auto event_time(model::TimePoint value)
    -> std::chrono::system_clock::time_point {
  using Clock = std::chrono::system_clock;
  using Milliseconds = std::chrono::milliseconds;
  const auto ms = std::clamp(
      Milliseconds{value.unix_milliseconds},
      std::chrono::duration_cast<Milliseconds>(Clock::duration::min()),
      std::chrono::duration_cast<Milliseconds>(Clock::duration::max()));
  return Clock::time_point{std::chrono::duration_cast<Clock::duration>(ms)};
}

auto native_user(const model::UserRef &user) -> std::string {
  return std::get<model::SatoriUserId>(user.id).id;
}
auto sender_id(const model::MessageReceived &message) -> std::string {
  if (const auto *user = std::get_if<model::KnownUser>(&message.sender))
    return native_user(user->user);
  return {};
}
auto message_kind(const model::SatoriConversationId &route)
    -> std::string_view {
  if (route.kind == Kind::Direct)
    return "private";
  return route.guild_id ? "group" : "channel";
}
// Detect commands only from a leading literal text run, never by joining
// text across a mention, unsupported element, or media attachment.
auto leading_text(const model::ReceivedBody &body) -> std::string {
  if (!body.empty()) {
    if (const auto *runs = std::get_if<model::ReceivedRichText>(&body.front());
        runs && !runs->empty()) {
      if (const auto *text = std::get_if<model::Text>(&runs->front()))
        return text->content;
    }
  }
  return {};
}
} // namespace

auto compatibility_message(const model::MessageReceived &message)
    -> common::MessageEvent {
  message.validate();
  const auto &route =
      std::get<model::SatoriConversationId>(message.message.conversation.id);
  if (!message.context.observed_self ||
      message.context.kind != message_kind(route) ||
      message.context.group_id != (route.guild_id ? route.channel_id : "") ||
      message.context.topic_id)
    throw std::invalid_argument("Satori event context mismatch");
  common::MessageEvent result{};
  result.type = common::EventType::message;
  result.post_type = "message";
  result.time = event_time(message.sent_at.value_or(message.received_at));
  result.self_id = native_user(*message.context.observed_self);
  result.message_type = message.context.kind;
  result.message_id = std::get<model::SatoriMessageId>(message.message.id).id;
  result.user_id = sender_id(message);
  result.channel_id = route.channel_id;
  if (route.kind == Kind::Channel && route.guild_id) {
    result.guild_id = route.guild_id;
    result.group_id = route.channel_id;
  }
  result.raw_message = leading_text(message.body);
  result.data = {{message_key, message}};
  return result;
}

auto compatibility_notice(const model::MessageDeleted &deleted,
                          std::string self_id) -> common::NoticeEvent {
  deleted.validate();
  const auto &route =
      std::get<model::SatoriConversationId>(deleted.message.conversation.id);
  common::NoticeEvent result{};
  result.type = common::EventType::notice;
  result.post_type = "notice";
  result.time = event_time(deleted.received_at);
  result.self_id = std::move(self_id);
  result.notice_type = "message-deleted";
  if (route.guild_id)
    result.group_id = route.channel_id;
  result.data = {{deleted_key, deleted.message}};
  return result;
}

auto compatibility_notice(const model::MessageUpdated &updated)
    -> common::NoticeEvent {
  const auto &message = updated.message;
  auto event = compatibility_message(message);
  common::NoticeEvent result{};
  result.type = common::EventType::notice;
  result.post_type = "notice";
  result.time =
      event_time(message.context.edited_at.value_or(message.received_at));
  result.self_id = std::move(event.self_id);
  result.notice_type = "message-updated";
  result.user_id = std::move(event.user_id);
  result.group_id = std::move(event.group_id);
  result.data = {{updated_key, updated}};
  return result;
}

auto SatoriPlatformAdapter::platform() const -> model::Platform {
  return model::Platform::Satori;
}

auto SatoriPlatformAdapter::normalize_message(
    const model::BotInstallationRef &installation,
    const common::MessageEvent &event, model::TimePoint received_at,
    std::string_view observation_id) const -> model::MessageReceived {
  detail::validate_installation(installation);
  auto message = event.data.at(message_key).get<model::MessageReceived>();
  const auto expected = compatibility_message(message);
  if (message.message.conversation.installation != installation ||
      event.message_id != expected.message_id ||
      event.user_id != expected.user_id || event.self_id != expected.self_id ||
      event.message_type != expected.message_type ||
      event.channel_id != expected.channel_id ||
      event.guild_id != expected.guild_id ||
      event.group_id != expected.group_id ||
      event.raw_message != expected.raw_message)
    throw std::invalid_argument("Satori event scope mismatch");
  message.received_at = received_at;
  if (const auto &reply = message.reply; reply && reply->reference()) {
    const auto ref = model::binding::EvidenceFactory::reply_ref(
        message.message, reply->reference()->target(),
        std::string{observation_id});
    message.reply = model::binding::EvidenceFactory::reply_info(
        message.message, ref, reply->author(), reply->relation(),
        reply->availability());
  }
  message.validate();
  return message;
}

auto SatoriPlatformAdapter::normalize_deleted_notice(
    const model::BotInstallationRef &installation,
    const common::NoticeEvent &event, model::TimePoint received_at) const
    -> std::optional<model::MessageDeleted> {
  if (event.notice_type != "message-deleted")
    return std::nullopt;
  detail::validate_installation(installation);
  auto ref = event.data.at(deleted_key).get<model::MessageRef>();
  if (ref.conversation.installation != installation)
    throw std::invalid_argument("Satori deletion scope mismatch");
  return model::MessageDeleted{std::move(ref), received_at};
}

auto SatoriPlatformAdapter::observed_self(
    const model::BotInstallationRef &installation,
    const common::MessageEvent &event) const -> std::optional<model::UserRef> {
  detail::validate_installation(installation);
  model::UserRef self{installation, model::SatoriUserId{event.self_id}};
  self.validate();
  return self;
}

auto SatoriPlatformAdapter::configured_conversation(
    const model::BotInstallationRef &installation,
    const model::ConfiguredConversation &target) const
    -> model::ConversationRef {
  detail::validate_installation(installation);
  target.validate();
  if (target.topic)
    throw std::invalid_argument("Satori topics are unsupported");
  // Configuration selects a channel ID. A guild is retained when it was
  // observed on a live message, not inferred from a channel selector.
  model::ConversationRef result{
      installation,
      model::SatoriConversationId{
          target.kind == model::ConfiguredConversationKind::Private
              ? Kind::Direct
              : Kind::Channel,
          target.native_id, std::nullopt}};
  result.validate();
  return result;
}

auto platform_adapter() -> std::shared_ptr<const SatoriPlatformAdapter> {
  return std::make_shared<const SatoriPlatformAdapter>();
}
} // namespace obcx::satori::bot
