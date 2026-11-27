#pragma once

#include "core/bot/bot_event_components.hpp"
#include "core/bot/capability_ids.hpp"

namespace obcx::satori::bot {
class SatoriEventIngressComponent final : public core::BotComponent {
public:
  SatoriEventIngressComponent(boost::asio::any_io_executor,
                              std::string installation_id, std::string self_id);
  auto descriptor() const -> core::ComponentDescriptor override;
  void install_capabilities(core::CapabilityRegistry &) override;
  void prepare(const core::CapabilityRegistry &) override;
  void start() override {}
  void stop() override;

private:
  std::shared_ptr<core::BotEventCapability> events_;
  std::string self_id_;
};
} // namespace obcx::satori::bot
