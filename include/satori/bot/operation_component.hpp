#pragma once

#include "core/bot/bot_component_runtime.hpp"
#include "core/bot/references.hpp"

namespace obcx::core {
class OperationRegistry;
}
namespace obcx::satori::bot {
class SatoriOperationsComponent final : public core::BotComponent {
public:
  SatoriOperationsComponent(obcx::bot::BotInstallationRef, bool local_files);
  auto descriptor() const -> core::ComponentDescriptor override;
  void install_capabilities(core::CapabilityRegistry &) override;
  void prepare(const core::CapabilityRegistry &) override;
  void start() override {}
  void stop() override;

private:
  const bool local_files_;
  std::shared_ptr<core::OperationRegistry> operations_;
};
} // namespace obcx::satori::bot
