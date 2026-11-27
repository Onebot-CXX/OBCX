#include "satori/bot/event_ingress.hpp"
#include "satori/bot/actions.hpp"
#include "satori/bot/capability_ids.hpp"
#include "satori/bot/platform_adapter.hpp"
#include "satori/bot/protocol.hpp"
#include "satori/bot/transport.hpp"
#include "satori/bot/types.hpp"

namespace obcx::satori::bot {
SatoriEventIngressComponent::SatoriEventIngressComponent(
    boost::asio::any_io_executor executor, std::string installation_id,
    std::string self_id)
    : events_(std::make_shared<core::BotEventCapability>(
          std::move(executor),
          core::BotEventContext{.installation_id = std::move(installation_id),
                                .surface = surface,
                                .platform = "satori"})),
      self_id_(std::move(self_id)) {}

auto SatoriEventIngressComponent::descriptor() const
    -> core::ComponentDescriptor {
  return {core::ComponentId{capability_ids::event_ingress_component},
          {core::CapabilityId{std::string{core::bot_capability_ids::events}}},
          capability_ids::protocol_and_transport()};
}

void SatoriEventIngressComponent::install_capabilities(
    core::CapabilityRegistry &r) {
  r.install(descriptor().id, descriptor().provides.front(), events_);
}

void SatoriEventIngressComponent::prepare(const core::CapabilityRegistry &r) {
  (void)r.get<SatoriProtocol>(core::CapabilityId{capability_ids::protocol});
  auto transport =
      r.get<SatoriTransport>(core::CapabilityId{capability_ids::transport});
  transport->set_event_callback(
      [events = events_, self_id = self_id_](
          const adapter::Event &event, const core::SelfIdentityOrigin &origin) {
        if (!events->active())
          return false;
        return std::visit(
            [&]<typename T>(const T &value) {
              if constexpr (std::same_as<T, adapter::LoginUpdated>)
                return true; // The transport owns self cache publication.
              else {
                const auto projected = [&] {
                  if constexpr (std::same_as<T, model::MessageReceived>)
                    return common::Event{compatibility_message(value)};
                  else if constexpr (std::same_as<T, model::MessageDeleted>)
                    return common::Event{compatibility_notice(value, self_id)};
                  else
                    return common::Event{compatibility_notice(value)};
                }();
                return events->publish(projected, origin).accepted() &&
                       events->active();
              }
            },
            event);
      });
  events_->activate();
}

void SatoriEventIngressComponent::stop() { events_->close(); }
} // namespace obcx::satori::bot
