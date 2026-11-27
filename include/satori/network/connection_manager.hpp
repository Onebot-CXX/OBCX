#pragma once

#include "core/bot/bot_queries.hpp"
#include "core/bot/bounded_file_reader.hpp"
#include "core/bot/self_identity_cache.hpp"
#include "satori/adapter/protocol_adapter.hpp"
#include "satori/bot/configuration.hpp"

namespace obcx::satori::network {
// Process-only, one manager per installation. Constructing it performs no I/O.
// The installation must keep its context running through stop and drain, and
// destroy the manager before destroying that context.
class SatoriConnectionManager final {
public:
  using EventCallback = std::function<bool(const adapter::Event &,
                                           const core::SelfIdentityOrigin &)>;
  struct UploadedAsset {
    std::string url;
    std::size_t bytes;
  };
  using UploadResult = obcx::bot::BotOperationResult<UploadedAsset>;
  using MediaResult = obcx::bot::BotOperationResult<obcx::bot::MediaBlob>;

  SatoriConnectionManager(boost::asio::io_context &, configuration::Connection,
                          obcx::bot::BotInstallationRef,
                          std::shared_ptr<core::BoundedFileReader>);
  ~SatoriConnectionManager();
  SatoriConnectionManager(const SatoriConnectionManager &) = delete;
  auto operator=(const SatoriConnectionManager &)
      -> SatoriConnectionManager & = delete;

  // Register the callback before enabling I/O. Invoked synchronously in
  // receive order under the authority fence; do not wait on other executors.
  // Return true only if ingress admitted the event.
  void start(EventCallback);
  // Terminal and idempotent. Revokes callbacks, identity and receipt authority
  // before directing the strand to cancel pending WS work.
  void stop() noexcept;
  [[nodiscard]] auto ready() const -> bool;
  [[nodiscard]] auto identity() const
      -> std::shared_ptr<core::SelfIdentityCache>;

  auto rpc(adapter::RpcRequest) -> boost::asio::awaitable<adapter::DecodedRpc>;
  auto upload(std::variant<obcx::bot::LocalFile, obcx::bot::BytesSource>,
              std::size_t maximum_bytes)
      -> boost::asio::awaitable<UploadResult>;
  // Only a current, exact receipt can authorize a download; no URL argument.
  auto read_media(obcx::bot::ReadMediaRequest)
      -> boost::asio::awaitable<MediaResult>;

private:
  struct State;
  std::shared_ptr<State> state_;
};
} // namespace obcx::satori::network
