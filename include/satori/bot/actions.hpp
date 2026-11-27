#pragma once

#include "core/bot/ids.hpp"

namespace obcx::satori::bot {
inline const auto &surface =
    obcx::bot::surface_for_platform(obcx::bot::Platform::Satori);

namespace actions {
inline const obcx::bot::ActionId user_get{"satori.user.get"};
inline const obcx::bot::ActionId guild_get{"satori.guild.get"};
inline const obcx::bot::ActionId channel_get{"satori.channel.get"};
inline const obcx::bot::ActionId guild_member_get{"satori.guild_member.get"};
inline const obcx::bot::ActionId message_update{"satori.message.update"};
inline const obcx::bot::ActionId reaction_create{"satori.reaction.create"};
inline const obcx::bot::ActionId reaction_delete{"satori.reaction.delete"};
} // namespace actions
} // namespace obcx::satori::bot
