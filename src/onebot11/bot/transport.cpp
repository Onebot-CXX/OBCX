#include "onebot11/bot/transport.hpp"
#include "onebot11/network/http/connection_manager.hpp"
#include "onebot11/network/websocket/connection_manager.hpp"
#include "standard_transport_access.hpp"

#include <stdexcept>
#include <type_traits>
#include <utility>

namespace obcx::core {
namespace {

auto network_config(
    const obcx::onebot11::configuration::WebSocketConnection &typed)
    -> common::ConnectionConfig {
  common::ConnectionConfig config;
  config.host = typed.host;
  config.port = typed.port;
  config.access_token = typed.access_token;
  config.connect_timeout = typed.connect_timeout;
  config.action_timeout = typed.action_timeout;
  return config;
}

auto network_config(const obcx::onebot11::configuration::HttpConnection &typed)
    -> common::ConnectionConfig {
  common::ConnectionConfig config;
  config.host = typed.host;
  config.port = typed.port;
  config.access_token = typed.access_token;
  config.use_ssl = typed.use_tls;
  config.connect_timeout = typed.connect_timeout;
  config.action_timeout = typed.action_timeout;
  return config;
}

auto transport_descriptor(std::string component_id,
                          const std::string_view protocol_capability)
    -> ComponentDescriptor {
  return {
      .id = ComponentId{std::move(component_id)},
      .provides = {CapabilityId{
          std::string{obcx::onebot11::bot::capability_ids::transport}}},
      .required = {CapabilityId{std::string{protocol_capability}}},
  };
}

} // namespace

class OneBot11TransportCapability::Impl {
public:
  using Manager =
      std::variant<std::monostate,
                   std::unique_ptr<network::WebSocketConnectionManager>,
                   std::unique_ptr<network::HttpConnectionManager>>;

  Impl(boost::asio::io_context &io_context, Config config)
      : io_context(&io_context), config(std::move(config)) {}

  boost::asio::io_context *io_context;
  Config config;
  std::shared_ptr<adapter::onebot11::ProtocolAdapter> protocol;
  Manager manager;
  EventCallback event_callback;
  std::shared_ptr<obcx::onebot11::bot::standard::StandardEventCapabilityV1>
      standard_events;
  network::onebot11::OriginCapture origin_capture;
  std::function<void(bool)> connection_callback;
  bool running{};
};

OneBot11TransportCapability::OneBot11TransportCapability(
    boost::asio::io_context &io_context, Config config)
    : impl_(std::make_unique<Impl>(io_context, std::move(config))) {}

OneBot11TransportCapability::~OneBot11TransportCapability() { stop(); }

void OneBot11TransportCapability::configure(
    std::shared_ptr<adapter::onebot11::ProtocolAdapter> protocol) {
  if (protocol == nullptr ||
      !std::holds_alternative<std::monostate>(impl_->manager)) {
    throw BotComponentRuntimeError(
        "OneBot transport can only be configured once with a protocol");
  }
  impl_->protocol = std::move(protocol);
  if (std::holds_alternative<obcx::onebot11::configuration::HttpConnection>(
          impl_->config)) {
    impl_->manager = std::make_unique<network::HttpConnectionManager>(
        *impl_->io_context, impl_->protocol);
  } else {
    impl_->manager = std::make_unique<network::WebSocketConnectionManager>(
        *impl_->io_context, *impl_->protocol);
  }
  if (impl_->standard_events)
    set_standard_events(impl_->standard_events);
  if (impl_->origin_capture)
    set_origin_capture(impl_->origin_capture);
  if (impl_->event_callback) {
    set_event_callback(impl_->event_callback);
  }
  if (impl_->connection_callback)
    set_connection_callback(impl_->connection_callback);
}

void OneBot11TransportCapability::start() {
  if (impl_->running) {
    return;
  }
  if (auto *manager =
          std::get_if<std::unique_ptr<network::WebSocketConnectionManager>>(
              &impl_->manager)) {
    if (const auto *reverse = std::get_if<
            obcx::onebot11::configuration::ReverseWebSocketConnection>(
            &impl_->config)) {
      (*manager)->listen({.host = reverse->listen_host,
                          .port = reverse->listen_port,
                          .path = reverse->path,
                          .access_token = reverse->access_token,
                          .handshake_timeout = reverse->handshake_timeout,
                          .action_timeout = reverse->action_timeout});
    } else {
      (*manager)->connect(network_config(
          std::get<obcx::onebot11::configuration::WebSocketConnection>(
              impl_->config)));
    }
  } else if (auto *manager =
                 std::get_if<std::unique_ptr<network::HttpConnectionManager>>(
                     &impl_->manager)) {
    const auto &http =
        std::get<obcx::onebot11::configuration::HttpConnection>(impl_->config);
    (*manager)->connect(network_config(http),
                        {.host = http.event_listen_host,
                         .port = http.event_listen_port,
                         .path = http.event_path,
                         .secret = http.event_secret,
                         .read_timeout = http.event_read_timeout});
  } else {
    throw BotComponentRuntimeError("OneBot transport is not configured");
  }
  impl_->running = true;
}

void OneBot11TransportCapability::stop() noexcept {
  // BotInstallation drains its executor after stopping components and
  // joins the runner. Do not block here (stop can run on that executor).
  try {
    if (auto *manager =
            std::get_if<std::unique_ptr<network::WebSocketConnectionManager>>(
                &impl_->manager)) {
      (void)(*manager)->disconnect();
    } else if (auto *manager =
                   std::get_if<std::unique_ptr<network::HttpConnectionManager>>(
                       &impl_->manager)) {
      (void)(*manager)->disconnect();
    }
  } catch (...) { // NOLINT(bugprone-empty-catch)
  }
  impl_->running = false;
}

void OneBot11TransportCapability::set_connection_callback(
    std::function<void(bool)> callback) {
  impl_->connection_callback = std::move(callback);
  if (auto *manager =
          std::get_if<std::unique_ptr<network::WebSocketConnectionManager>>(
              &impl_->manager))
    (*manager)->set_connection_callback(impl_->connection_callback);
  else if (auto *manager =
               std::get_if<std::unique_ptr<network::HttpConnectionManager>>(
                   &impl_->manager))
    (*manager)->set_connection_callback(impl_->connection_callback);
}

void OneBot11TransportCapability::set_standard_events(
    std::shared_ptr<obcx::onebot11::bot::standard::StandardEventCapabilityV1>
        events) {
  impl_->standard_events = std::move(events);
  std::visit(
      [&](auto &manager) {
        if constexpr (!std::same_as<std::decay_t<decltype(manager)>,
                                    std::monostate>)
          manager->set_standard_events(impl_->standard_events);
      },
      impl_->manager);
}

void OneBot11TransportCapability::set_origin_capture(
    network::onebot11::OriginCapture capture) {
  impl_->origin_capture = std::move(capture);
  std::visit(
      [&](auto &manager) {
        if constexpr (!std::same_as<std::decay_t<decltype(manager)>,
                                    std::monostate>)
          manager->set_origin_capture(impl_->origin_capture);
      },
      impl_->manager);
}

auto OneBot11TransportCapability::send_profile_action(
    std::string payload, std::uint64_t echo, SelfIdentityOrigin origin,
    network::onebot11::OriginValidation validate,
    network::onebot11::ProfilePublication publish)
    -> boost::asio::awaitable<SelfIdentityCache::Result> {
  if (auto *manager =
          std::get_if<std::unique_ptr<network::WebSocketConnectionManager>>(
              &impl_->manager))
    co_return co_await (*manager)->send_profile_action(
        std::move(payload), echo, std::move(origin), std::move(validate),
        std::move(publish));
  if (auto *manager =
          std::get_if<std::unique_ptr<network::HttpConnectionManager>>(
              &impl_->manager))
    co_return co_await (*manager)->send_profile_action(
        std::move(payload), echo, std::move(origin), std::move(validate),
        std::move(publish));
  co_return network::onebot11::retired_profile();
}

void OneBot11TransportCapability::set_event_callback(EventCallback callback) {
  impl_->event_callback = std::move(callback);
  if (auto *manager =
          std::get_if<std::unique_ptr<network::WebSocketConnectionManager>>(
              &impl_->manager)) {
    (*manager)->set_event_callback(impl_->event_callback);
  } else if (auto *manager =
                 std::get_if<std::unique_ptr<network::HttpConnectionManager>>(
                     &impl_->manager)) {
    (*manager)->set_event_callback(impl_->event_callback);
  }
}

auto OneBot11TransportCapability::is_connected() const -> bool {
  if (const auto *manager =
          std::get_if<std::unique_ptr<network::WebSocketConnectionManager>>(
              &impl_->manager)) {
    return (*manager)->is_connected();
  }
  if (const auto *manager =
          std::get_if<std::unique_ptr<network::HttpConnectionManager>>(
              &impl_->manager)) {
    return (*manager)->is_connected();
  }
  return false;
}

auto OneBot11TransportCapability::send_action(std::string payload,
                                              const std::uint64_t echo)
    -> boost::asio::awaitable<std::string> {
  if (auto *manager =
          std::get_if<std::unique_ptr<network::WebSocketConnectionManager>>(
              &impl_->manager)) {
    co_return co_await (*manager)->send_action_and_wait_async(
        std::move(payload), echo);
  }
  if (auto *manager =
          std::get_if<std::unique_ptr<network::HttpConnectionManager>>(
              &impl_->manager)) {
    co_return co_await (*manager)->send_action_and_wait_async(
        std::move(payload), echo);
  }
  throw BotComponentRuntimeError("OneBot transport is not configured");
}

OneBot11WebSocketTransportComponent::OneBot11WebSocketTransportComponent(
    boost::asio::io_context &io_context,
    obcx::onebot11::configuration::WebSocketConnection config)
    : transport_(std::make_shared<OneBot11TransportCapability>(
          io_context, std::move(config))) {}

auto OneBot11WebSocketTransportComponent::descriptor() const
    -> ComponentDescriptor {
  return transport_descriptor("onebot11.transport.websocket",
                              obcx::onebot11::bot::capability_ids::protocol);
}

void OneBot11WebSocketTransportComponent::install_capabilities(
    CapabilityRegistry &registry) {
  registry.install<OneBot11Transport>(
      ComponentId{"onebot11.transport.websocket"},
      CapabilityId{std::string{obcx::onebot11::bot::capability_ids::transport}},
      transport_);
}

void OneBot11WebSocketTransportComponent::prepare(
    const CapabilityRegistry &registry) {
  transport_->configure(
      registry.get<adapter::onebot11::ProtocolAdapter>(CapabilityId{
          std::string{obcx::onebot11::bot::capability_ids::protocol}}));
}

void OneBot11WebSocketTransportComponent::start() { transport_->start(); }
void OneBot11WebSocketTransportComponent::stop() { transport_->stop(); }

OneBot11ReverseWebSocketTransportComponent::
    OneBot11ReverseWebSocketTransportComponent(
        boost::asio::io_context &io_context,
        obcx::onebot11::configuration::ReverseWebSocketConnection config)
    : transport_(std::make_shared<OneBot11TransportCapability>(
          io_context, std::move(config))) {}

auto OneBot11ReverseWebSocketTransportComponent::descriptor() const
    -> ComponentDescriptor {
  return transport_descriptor("onebot11.transport.reverse-websocket",
                              obcx::onebot11::bot::capability_ids::protocol);
}

void OneBot11ReverseWebSocketTransportComponent::install_capabilities(
    CapabilityRegistry &registry) {
  registry.install<OneBot11Transport>(
      ComponentId{"onebot11.transport.reverse-websocket"},
      CapabilityId{std::string{obcx::onebot11::bot::capability_ids::transport}},
      transport_);
}

void OneBot11ReverseWebSocketTransportComponent::prepare(
    const CapabilityRegistry &registry) {
  transport_->configure(
      registry.get<adapter::onebot11::ProtocolAdapter>(CapabilityId{
          std::string{obcx::onebot11::bot::capability_ids::protocol}}));
}

void OneBot11ReverseWebSocketTransportComponent::start() {
  transport_->start();
}
void OneBot11ReverseWebSocketTransportComponent::stop() { transport_->stop(); }

OneBot11HttpTransportComponent::OneBot11HttpTransportComponent(
    boost::asio::io_context &io_context,
    obcx::onebot11::configuration::HttpConnection config)
    : transport_(std::make_shared<OneBot11TransportCapability>(
          io_context, std::move(config))) {}

auto OneBot11HttpTransportComponent::descriptor() const -> ComponentDescriptor {
  return transport_descriptor("onebot11.transport.http",
                              obcx::onebot11::bot::capability_ids::protocol);
}

void OneBot11HttpTransportComponent::install_capabilities(
    CapabilityRegistry &registry) {
  registry.install<OneBot11Transport>(
      ComponentId{"onebot11.transport.http"},
      CapabilityId{std::string{obcx::onebot11::bot::capability_ids::transport}},
      transport_);
}

void OneBot11HttpTransportComponent::prepare(
    const CapabilityRegistry &registry) {
  transport_->configure(
      registry.get<adapter::onebot11::ProtocolAdapter>(CapabilityId{
          std::string{obcx::onebot11::bot::capability_ids::protocol}}));
}

void OneBot11HttpTransportComponent::start() { transport_->start(); }
void OneBot11HttpTransportComponent::stop() { transport_->stop(); }

} // namespace obcx::core

namespace obcx::onebot11::bot::standard::detail {

auto StandardTransportAccess::send(
    core::OneBot11TransportCapability &transport, NativeAction action,
    ExecutionMode mode, std::string parameters, std::uint64_t echo,
    std::shared_ptr<StandardCallState> call,
    std::shared_ptr<core::SelfIdentityCache> identity,
    core::SelfIdentityOrigin origin) -> CapturedStandardSend {
  if (auto *manager =
          std::get_if<std::unique_ptr<network::WebSocketConnectionManager>>(
              &transport.impl_->manager)) {
    if (*manager) {
      auto operation = (*manager)->send_standard_action(
          action, mode, std::move(parameters), echo, std::move(call),
          std::move(identity), std::move(origin));
      return {StandardWireTransport::WebSocket, std::move(operation)};
    }
  } else if (auto *manager =
                 std::get_if<std::unique_ptr<network::HttpConnectionManager>>(
                     &transport.impl_->manager)) {
    if (*manager) {
      auto operation = (*manager)->send_standard_action(
          action, mode, std::move(parameters), std::move(call),
          std::move(identity), std::move(origin));
      return {StandardWireTransport::Http, std::move(operation)};
    }
  }
  throw core::BotComponentRuntimeError("OneBot transport is not configured");
}

} // namespace obcx::onebot11::bot::standard::detail

namespace obcx::onebot11::bot::detail {
auto FileTransportAccess::send(
    core::OneBot11TransportCapability &transport, FileQueryKind kind,
    std::string parameters, std::uint64_t echo,
    std::shared_ptr<standard::detail::StandardCallState> call,
    std::shared_ptr<core::SelfIdentityCache> identity,
    core::SelfIdentityOrigin origin) -> standard::detail::CapturedStandardSend {
  (void)file_query_name(kind);
  if (auto *manager =
          std::get_if<std::unique_ptr<network::WebSocketConnectionManager>>(
              &transport.impl_->manager)) {
    if (*manager) {
      auto operation = (*manager)->send_file_query(
          kind, std::move(parameters), echo, std::move(call),
          std::move(identity), std::move(origin));
      return {standard::detail::StandardWireTransport::WebSocket,
              std::move(operation)};
    }
  } else if (auto *manager =
                 std::get_if<std::unique_ptr<network::HttpConnectionManager>>(
                     &transport.impl_->manager)) {
    if (*manager) {
      auto operation = (*manager)->send_file_query(
          kind, std::move(parameters), std::move(call), std::move(identity),
          std::move(origin));
      return {standard::detail::StandardWireTransport::Http,
              std::move(operation)};
    }
  }
  throw core::BotComponentRuntimeError("QQ file transport is not configured");
}
} // namespace obcx::onebot11::bot::detail
