#include "satori/bot/transport.hpp"
#include "satori/bot/capability_ids.hpp"
#include "satori/bot/protocol.hpp"

namespace obcx::satori::bot {
SatoriTransportCapability::SatoriTransportCapability(
    boost::asio::io_context &executor, configuration::Connection config,
    obcx::bot::BotInstallationRef installation,
    std::shared_ptr<core::BoundedFileReader> reader)
    : manager_(executor, std::move(config), std::move(installation),
               std::move(reader)) {}

void SatoriTransportCapability::set_event_callback(
    Manager::EventCallback callback) {
  if (!callback || started_ || event_callback_)
    throw core::BotComponentRuntimeError(
        "Satori ingress must subscribe once before start");
  event_callback_ = std::move(callback);
}

void SatoriTransportCapability::start() {
  started_ = true;
  manager_.start(std::move(event_callback_));
}
void SatoriTransportCapability::stop() noexcept { manager_.stop(); }

auto SatoriTransportCapability::identity() const
    -> std::shared_ptr<core::SelfIdentityCache> {
  return manager_.identity();
}
auto SatoriTransportCapability::rpc(adapter::RpcRequest request)
    -> boost::asio::awaitable<adapter::DecodedRpc> {
  return manager_.rpc(std::move(request));
}
auto SatoriTransportCapability::upload(FileSource source,
                                       std::size_t maximum_bytes)
    -> boost::asio::awaitable<Manager::UploadResult> {
  return manager_.upload(std::move(source), maximum_bytes);
}
auto SatoriTransportCapability::read_media(obcx::bot::ReadMediaRequest request)
    -> boost::asio::awaitable<Manager::MediaResult> {
  return manager_.read_media(std::move(request));
}

SatoriTransportComponent::SatoriTransportComponent(
    boost::asio::io_context &executor, configuration::Connection config,
    obcx::bot::BotInstallationRef installation,
    std::shared_ptr<core::BoundedFileReader> reader)
    : transport_(std::make_shared<SatoriTransportCapability>(
          executor, std::move(config), std::move(installation),
          std::move(reader))) {}

auto SatoriTransportComponent::descriptor() const -> core::ComponentDescriptor {
  return {core::ComponentId{capability_ids::transport},
          {core::CapabilityId{capability_ids::transport}},
          {core::CapabilityId{capability_ids::protocol}}};
}
void SatoriTransportComponent::install_capabilities(
    core::CapabilityRegistry &r) {
  r.install<SatoriTransport>(descriptor().id,
                             core::CapabilityId{capability_ids::transport},
                             transport_);
}
void SatoriTransportComponent::prepare(const core::CapabilityRegistry &r) {
  (void)r.get<SatoriProtocol>(core::CapabilityId{capability_ids::protocol});
}
void SatoriTransportComponent::start() { transport_->start(); }
void SatoriTransportComponent::stop() { transport_->stop(); }
} // namespace obcx::satori::bot
