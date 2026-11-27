#pragma once

#include "core/bot/platform_adapter.hpp"

namespace obcx::satori::bot {
class SatoriPlatformAdapter final : public core::PlatformAdapter {
public:
  auto platform() const -> obcx::bot::Platform override;
  auto supports_topics() const noexcept -> bool override { return false; }
  auto normalize_message(const obcx::bot::BotInstallationRef &,
                         const common::MessageEvent &, obcx::bot::TimePoint,
                         std::string_view observation_id) const
      -> obcx::bot::MessageReceived override;
  auto normalize_deleted_notice(const obcx::bot::BotInstallationRef &,
                                const common::NoticeEvent &,
                                obcx::bot::TimePoint) const
      -> std::optional<obcx::bot::MessageDeleted> override;
  auto observed_self(const obcx::bot::BotInstallationRef &,
                     const common::MessageEvent &) const
      -> std::optional<obcx::bot::UserRef> override;
  auto configured_conversation(const obcx::bot::BotInstallationRef &,
                               const obcx::bot::ConfiguredConversation &) const
      -> obcx::bot::ConversationRef override;
};

auto platform_adapter() -> std::shared_ptr<const SatoriPlatformAdapter>;
// Process-owned bridge from decoded events to the common ingress bus. It
// carries scoped values only, never raw Satori markup, login data or asset
// URLs.
auto compatibility_message(const obcx::bot::MessageReceived &)
    -> common::MessageEvent;
auto compatibility_notice(const obcx::bot::MessageDeleted &,
                          std::string self_id) -> common::NoticeEvent;
auto compatibility_notice(const obcx::bot::MessageUpdated &)
    -> common::NoticeEvent;
} // namespace obcx::satori::bot
