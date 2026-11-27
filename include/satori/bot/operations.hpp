#pragma once

#include "core/bot/bot_queries.hpp"
#include "satori/bot/actions.hpp"
#include "satori/bot/types.hpp"

namespace obcx::satori::bot {
struct GetUserRequest {
  inline static const auto &action = actions::user_get;
  model::UserRef user;
  void validate() const {
    detail::validate_installation(user.installation);
    user.validate();
  }
};
struct GetGuildRequest {
  inline static const auto &action = actions::guild_get;
  model::BotInstallationRef installation;
  std::string guild_id;
  void validate() const {
    detail::validate_installation(installation);
    model::detail::validate_native_identifier(guild_id, "Satori guild ID",
                                              1024);
  }
};
struct GetChannelRequest {
  inline static const auto &action = actions::channel_get;
  model::ConversationRef channel;
  void validate() const {
    detail::validate_installation(channel.installation);
    channel.validate();
  }
};
struct GetGuildMemberRequest {
  inline static const auto &action = actions::guild_member_get;
  model::ConversationRef channel;
  model::UserRef user;
  void validate() const {
    detail::validate_installation(channel.installation);
    channel.validate();
    user.validate();
    if (!std::get<model::SatoriConversationId>(channel.id).guild_id ||
        user.installation != channel.installation)
      throw std::invalid_argument("Satori guild member scope mismatch");
  }
};
// Message updates accept portable text and mentions, not native markup.
struct UpdateMessageRequest {
  inline static const auto &action = actions::message_update;
  model::MessageRef message;
  model::RichText text;
  void validate() const {
    detail::validate_installation(message.conversation.installation);
    message.validate();
    if (text.empty())
      throw std::invalid_argument("Satori message update requires text");
    model::validate_rich_text(text, message.conversation.installation);
  }
};
struct UpdateMessageReceipt {
  model::MessageRef message;
  void validate() const {
    detail::validate_installation(message.conversation.installation);
    message.validate();
  }
};
struct CreateReactionRequest {
  inline static const auto &action = actions::reaction_create;
  model::MessageRef message;
  std::string emoji_id;
  void validate() const {
    detail::validate_installation(message.conversation.installation);
    message.validate();
    detail::validate_emoji(emoji_id);
  }
};
struct DeleteReactionRequest {
  inline static const auto &action = actions::reaction_delete;
  model::MessageRef message;
  std::string emoji_id;
  // No user selects the owning bot's reaction under the Satori contract.
  std::optional<model::UserRef> user;
  void validate() const { ReactionReceipt{message, emoji_id, user}.validate(); }
};

namespace detail {
template <typename Request, typename Result, bool SideEffect>
struct SatoriOperation : model::OperationContract<Request, Result, SideEffect> {
  static auto supports_surface(const model::SurfaceId &value) -> bool {
    return value == surface;
  }
};
} // namespace detail
} // namespace obcx::satori::bot

namespace obcx::bot {
OBCX_BOT_FIELDS(satori::bot::GetUserRequest, OBCX_BOT_FIELD(user));
OBCX_BOT_FIELDS(satori::bot::GetGuildRequest, OBCX_BOT_FIELD(installation),
                OBCX_BOT_FIELD(guild_id));
OBCX_BOT_FIELDS(satori::bot::GetChannelRequest, OBCX_BOT_FIELD(channel));
OBCX_BOT_FIELDS(satori::bot::GetGuildMemberRequest, OBCX_BOT_FIELD(channel),
                OBCX_BOT_FIELD(user));
OBCX_BOT_FIELDS(satori::bot::UpdateMessageRequest, OBCX_BOT_FIELD(message),
                OBCX_BOT_FIELD(text));
OBCX_BOT_FIELDS(satori::bot::UpdateMessageReceipt, OBCX_BOT_FIELD(message));
OBCX_BOT_FIELDS(satori::bot::CreateReactionRequest, OBCX_BOT_FIELD(message),
                OBCX_BOT_FIELD(emoji_id));
OBCX_BOT_FIELDS(satori::bot::DeleteReactionRequest, OBCX_BOT_FIELD(message),
                OBCX_BOT_FIELD(emoji_id), OBCX_BOT_FIELD(user));

template <>
struct OperationTraits<satori::bot::GetUserRequest>
    : satori::bot::detail::SatoriOperation<satori::bot::GetUserRequest,
                                           satori::bot::UserInfo, false> {
  static auto installation(const request_type &r)
      -> const BotInstallationRef & {
    return r.user.installation;
  }
  static void validate_result(const request_type &r, const result_type &v) {
    v.validate();
    if (v.user != r.user)
      throw std::invalid_argument("Satori operation result scope mismatch");
  }
};

template <>
struct OperationTraits<satori::bot::GetGuildRequest>
    : satori::bot::detail::SatoriOperation<satori::bot::GetGuildRequest,
                                           satori::bot::GuildInfo, false> {
  static auto installation(const request_type &r)
      -> const BotInstallationRef & {
    return r.installation;
  }
  static void validate_result(const request_type &r, const result_type &v) {
    v.validate();
    if (v.installation != r.installation || v.guild_id != r.guild_id)
      throw std::invalid_argument("Satori operation result scope mismatch");
  }
};

template <>
struct OperationTraits<satori::bot::GetChannelRequest>
    : satori::bot::detail::SatoriOperation<satori::bot::GetChannelRequest,
                                           satori::bot::ChannelInfo, false> {
  static auto installation(const request_type &r)
      -> const BotInstallationRef & {
    return r.channel.installation;
  }
  static void validate_result(const request_type &r, const result_type &v) {
    v.validate();
    if (v.channel != r.channel)
      throw std::invalid_argument("Satori operation result scope mismatch");
  }
};

template <>
struct OperationTraits<satori::bot::GetGuildMemberRequest>
    : satori::bot::detail::SatoriOperation<satori::bot::GetGuildMemberRequest,
                                           ::obcx::bot::MemberInfo, false> {
  static auto installation(const request_type &r)
      -> const BotInstallationRef & {
    return r.channel.installation;
  }
  static void validate_result(const request_type &r, const result_type &v) {
    v.validate();
    if (v.conversation != r.channel || v.user != r.user)
      throw std::invalid_argument("Satori operation result scope mismatch");
  }
};

template <>
struct OperationTraits<satori::bot::UpdateMessageRequest>
    : satori::bot::detail::SatoriOperation<satori::bot::UpdateMessageRequest,
                                           satori::bot::UpdateMessageReceipt,
                                           true> {
  static auto installation(const request_type &r)
      -> const BotInstallationRef & {
    return r.message.conversation.installation;
  }
  static void validate_result(const request_type &r, const result_type &v) {
    v.validate();
    if (v.message != r.message)
      throw std::invalid_argument("Satori operation result scope mismatch");
  }
};

template <>
struct OperationTraits<satori::bot::CreateReactionRequest>
    : satori::bot::detail::SatoriOperation<satori::bot::CreateReactionRequest,
                                           satori::bot::ReactionReceipt, true> {
  static auto installation(const request_type &r)
      -> const BotInstallationRef & {
    return r.message.conversation.installation;
  }
  static void validate_result(const request_type &r, const result_type &v) {
    v.validate();
    if (v.message != r.message || v.emoji_id != r.emoji_id || v.user)
      throw std::invalid_argument("Satori operation result scope mismatch");
  }
};

template <>
struct OperationTraits<satori::bot::DeleteReactionRequest>
    : satori::bot::detail::SatoriOperation<satori::bot::DeleteReactionRequest,
                                           satori::bot::ReactionReceipt, true> {
  static auto installation(const request_type &r)
      -> const BotInstallationRef & {
    return r.message.conversation.installation;
  }
  static void validate_result(const request_type &r, const result_type &v) {
    v.validate();
    if (v.message != r.message || v.emoji_id != r.emoji_id || v.user != r.user)
      throw std::invalid_argument("Satori operation result scope mismatch");
  }
};
} // namespace obcx::bot
