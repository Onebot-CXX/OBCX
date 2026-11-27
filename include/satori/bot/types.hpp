#pragma once

#include "core/bot/bot_messaging.hpp"

namespace obcx::satori::bot {
namespace model = obcx::bot;

namespace detail {
inline void validate_installation(const model::BotInstallationRef &value) {
  value.validate();
  if (value.platform != model::Platform::Satori)
    throw std::invalid_argument("Satori installation required");
}
inline void validate_name(const std::optional<std::string> &value,
                          std::size_t maximum = 2048) {
  if (value)
    model::detail::validate_native_identifier(*value, "Satori profile name",
                                              maximum);
}
inline void validate_emoji(std::string_view id) {
  model::detail::validate_native_identifier(id, "Satori emoji ID", 1024);
}
} // namespace detail

struct UserInfo {
  model::UserRef user;
  std::optional<std::string> name;
  std::optional<std::string> nick;
  std::optional<bool> is_bot;
  void validate() const {
    detail::validate_installation(user.installation);
    user.validate();
    detail::validate_name(name, 1024);
    detail::validate_name(nick);
  }
};
struct GuildInfo {
  model::BotInstallationRef installation;
  std::string guild_id;
  std::optional<std::string> name;
  void validate() const {
    detail::validate_installation(installation);
    model::detail::validate_native_identifier(guild_id, "Satori guild ID",
                                              1024);
    detail::validate_name(name);
  }
};
struct ChannelInfo {
  model::ConversationRef channel;
  std::optional<std::string> name;
  void validate() const {
    detail::validate_installation(channel.installation);
    channel.validate();
    detail::validate_name(name);
  }
};
struct ReactionReceipt {
  model::MessageRef message;
  std::string emoji_id;
  std::optional<model::UserRef> user;
  void validate() const {
    detail::validate_installation(message.conversation.installation);
    message.validate();
    detail::validate_emoji(emoji_id);
    if (user) {
      user->validate();
      if (user->installation != message.conversation.installation)
        throw std::invalid_argument("Satori reaction user scope mismatch");
    }
  }
};
} // namespace obcx::satori::bot

namespace obcx::bot {
OBCX_BOT_FIELDS(satori::bot::UserInfo, OBCX_BOT_FIELD(user),
                OBCX_BOT_FIELD(name), OBCX_BOT_FIELD(nick),
                OBCX_BOT_FIELD(is_bot));
OBCX_BOT_FIELDS(satori::bot::GuildInfo, OBCX_BOT_FIELD(installation),
                OBCX_BOT_FIELD(guild_id), OBCX_BOT_FIELD(name));
OBCX_BOT_FIELDS(satori::bot::ChannelInfo, OBCX_BOT_FIELD(channel),
                OBCX_BOT_FIELD(name));
OBCX_BOT_FIELDS(satori::bot::ReactionReceipt, OBCX_BOT_FIELD(message),
                OBCX_BOT_FIELD(emoji_id), OBCX_BOT_FIELD(user));
} // namespace obcx::bot
