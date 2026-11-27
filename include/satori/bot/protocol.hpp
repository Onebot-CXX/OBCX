#pragma once

#include "core/bot/bot_component_runtime.hpp"
#include "satori/adapter/element_codec.hpp"

namespace obcx::satori::bot {
// The wire codecs are stateless. This capability exposes the portable markup
// encoder while the manager owns the Satori RPC and event wire boundary.
class SatoriProtocol final {
public:
  auto encode_body(const obcx::bot::ConversationRef &target,
                   const obcx::bot::MessageBody &body,
                   const std::optional<obcx::bot::MessageRef> &reply,
                   const std::vector<std::optional<std::string>> &uploads) const
      -> std::string;
};

class SatoriProtocolComponent final : public core::BotComponent {
public:
  [[nodiscard]] auto descriptor() const -> core::ComponentDescriptor override;
  void install_capabilities(core::CapabilityRegistry &) override;
  void prepare(const core::CapabilityRegistry &) override {}
  void start() override {}
  void stop() override {}
};
} // namespace obcx::satori::bot
