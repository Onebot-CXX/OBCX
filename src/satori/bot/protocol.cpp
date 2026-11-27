#include "satori/bot/protocol.hpp"
#include "satori/bot/capability_ids.hpp"

namespace obcx::satori::bot {
auto SatoriProtocol::encode_body(
    const obcx::bot::ConversationRef &target,
    const obcx::bot::MessageBody &body,
    const std::optional<obcx::bot::MessageRef> &reply,
    const std::vector<std::optional<std::string>> &uploads) const
    -> std::string {
  return adapter::encode_body(target, body, reply, uploads);
}

auto SatoriProtocolComponent::descriptor() const -> core::ComponentDescriptor {
  return {core::ComponentId{capability_ids::protocol},
          {core::CapabilityId{capability_ids::protocol}},
          {}};
}

void SatoriProtocolComponent::install_capabilities(
    core::CapabilityRegistry &r) {
  r.install(descriptor().id, core::CapabilityId{capability_ids::protocol},
            std::make_shared<SatoriProtocol>());
}
} // namespace obcx::satori::bot
