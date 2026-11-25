#pragma once
#include "core/bot/platform_adapter.hpp"
#include <memory>

namespace obcx::telegram::bot {
// Process-only projections of Telegram Bot API values.
std::string normalize_username(std::string_view username);
void validate_installation(const obcx::bot::BotInstallationRef &);
obcx::bot::MediaKind portable_media_kind(obcx::bot::TelegramMediaId::Kind);
std::shared_ptr<const core::PlatformAdapter> platform_adapter();
obcx::bot::ConversationRef native_conversation(
    const obcx::bot::BotInstallationRef &, const obcx::bot::Json &message);
obcx::bot::MessageRef native_message_reference(
    const obcx::bot::BotInstallationRef &, const obcx::bot::Json &);
obcx::bot::UserRef native_user(const obcx::bot::BotInstallationRef &,
                               std::int64_t id);
// Same selected-field precedence as ingress. Malformed selected identity
// throws; send proof callers isolate that failure without falling back.
obcx::bot::Sender native_sender(const obcx::bot::BotInstallationRef &,
                                const obcx::bot::Json &message);
obcx::bot::MessageReceived normalize_native_message(
    const obcx::bot::BotInstallationRef &, const obcx::bot::Json &,
    obcx::bot::TimePoint, std::string_view observation);
std::optional<obcx::bot::ReceivedMedia> native_media(
    const obcx::bot::BotInstallationRef &, const obcx::bot::Json &message);
} // namespace obcx::telegram::bot
