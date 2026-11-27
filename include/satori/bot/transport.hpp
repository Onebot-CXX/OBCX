#pragma once

#include "core/bot/bot_component_runtime.hpp"
#include "satori/network/connection_manager.hpp"

namespace obcx::satori::bot {
class SatoriTransport {
public:
  using Manager = network::SatoriConnectionManager;
  using FileSource = std::variant<obcx::bot::LocalFile, obcx::bot::BytesSource>;
  virtual ~SatoriTransport() = default;
  virtual void set_event_callback(Manager::EventCallback callback) = 0;
  [[nodiscard]] virtual auto identity() const
      -> std::shared_ptr<core::SelfIdentityCache> = 0;
  virtual auto rpc(adapter::RpcRequest)
      -> boost::asio::awaitable<adapter::DecodedRpc> = 0;
  virtual auto upload(FileSource, std::size_t maximum_bytes)
      -> boost::asio::awaitable<Manager::UploadResult> = 0;
  virtual auto read_media(obcx::bot::ReadMediaRequest)
      -> boost::asio::awaitable<Manager::MediaResult> = 0;
};

class SatoriTransportCapability final : public SatoriTransport {
public:
  SatoriTransportCapability(boost::asio::io_context &,
                            configuration::Connection,
                            obcx::bot::BotInstallationRef,
                            std::shared_ptr<core::BoundedFileReader>);
  void set_event_callback(Manager::EventCallback) override;
  [[nodiscard]] auto identity() const
      -> std::shared_ptr<core::SelfIdentityCache> override;
  auto rpc(adapter::RpcRequest)
      -> boost::asio::awaitable<adapter::DecodedRpc> override;
  auto upload(FileSource, std::size_t maximum_bytes)
      -> boost::asio::awaitable<Manager::UploadResult> override;
  auto read_media(obcx::bot::ReadMediaRequest)
      -> boost::asio::awaitable<Manager::MediaResult> override;
  void start();
  void stop() noexcept;

private:
  Manager manager_;
  Manager::EventCallback event_callback_;
  bool started_{};
};

class SatoriTransportComponent final : public core::BotComponent {
public:
  SatoriTransportComponent(boost::asio::io_context &, configuration::Connection,
                           obcx::bot::BotInstallationRef,
                           std::shared_ptr<core::BoundedFileReader>);
  [[nodiscard]] auto descriptor() const -> core::ComponentDescriptor override;
  void install_capabilities(core::CapabilityRegistry &) override;
  void prepare(const core::CapabilityRegistry &) override;
  void start() override;
  void stop() override;

private:
  std::shared_ptr<SatoriTransportCapability> transport_;
};
} // namespace obcx::satori::bot
