#pragma once

#include "common/message_type.hpp"
#include "network/connection_config.hpp"
#include "network/http_client.hpp"
#include "onebot11/adapter/protocol_adapter.hpp"
#include "onebot11/bot/detail/file_query.hpp"
#include "onebot11/bot/detail/standard_call_state.hpp"
#include "onebot11/bot/standard_event_runtime.hpp"
#include "onebot11/network/receive_origin.hpp"

#include <boost/asio/awaitable.hpp>
#include <boost/asio/io_context.hpp>
#include <chrono>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>

namespace obcx::onebot11::bot::standard::detail {
enum class NativeAction : std::uint8_t;
}

namespace obcx::network {
namespace asio = boost::asio;

// Sends OneBot 11 HTTP actions and receives HTTP POST event reports.
class HttpConnectionManager {
public:
  using EventCallback = onebot11::EventCallback;
  struct EventListenerConfig {
    std::string host;
    std::uint16_t port{};
    std::string path;
    std::string secret;
    std::chrono::milliseconds read_timeout{};
  };

  HttpConnectionManager(
      asio::io_context &ioc,
      std::shared_ptr<adapter::onebot11::ProtocolAdapter> adapter);
  ~HttpConnectionManager();

  HttpConnectionManager(const HttpConnectionManager &) = delete;
  auto operator=(const HttpConnectionManager &)
      -> HttpConnectionManager & = delete;
  HttpConnectionManager(HttpConnectionManager &&) = delete;
  auto operator=(HttpConnectionManager &&) -> HttpConnectionManager & = delete;

  // OneBot HTTP transport operations.
  void connect(const common::ConnectionConfig &config,
               EventListenerConfig event_config);
  // Retire admission and close the acceptor immediately. The returned future
  // (invalid if never started) becomes ready after inbound sessions and
  // accept/retry operations drain. Keep the io_context running until then;
  // do not wait on this future from the io_context's threads.
  auto disconnect() -> std::shared_future<void>;
  [[nodiscard]] auto is_connected() const -> bool;
  auto send_action_and_wait_async(
      std::string action_payload, uint64_t echo_id,
      std::optional<std::uint64_t> expected_epoch = std::nullopt)
      -> asio::awaitable<std::string>;
  auto send_profile_action(std::string payload, std::uint64_t echo,
                           core::SelfIdentityOrigin origin,
                           onebot11::OriginValidation validate,
                           onebot11::ProfilePublication publish)
      -> asio::awaitable<core::SelfIdentityCache::Result>;
  // Process-only: parameters is an owned, typed-prepared native params object.
  // A call state belongs to exactly one invocation; no replay or rebasing.
  auto send_standard_action(
      obcx::onebot11::bot::standard::detail::NativeAction action,
      obcx::onebot11::bot::standard::ExecutionMode mode, std::string parameters,
      std::shared_ptr<obcx::onebot11::bot::standard::detail::StandardCallState>
          call,
      std::shared_ptr<core::SelfIdentityCache> identity,
      core::SelfIdentityOrigin origin) -> asio::awaitable<void>;
  auto send_file_query(
      obcx::onebot11::bot::detail::FileQueryKind kind, std::string parameters,
      std::shared_ptr<obcx::onebot11::bot::standard::detail::StandardCallState>
          call,
      std::shared_ptr<core::SelfIdentityCache> identity,
      core::SelfIdentityOrigin origin) -> asio::awaitable<void>;
  void set_origin_capture(onebot11::OriginCapture capture);
  void set_event_callback(EventCallback callback);
  void set_standard_events(
      std::shared_ptr<
          obcx::onebot11::bot::standard::StandardEventCapabilityV1>);
  void set_connection_callback(std::function<void(bool)> callback);
  [[nodiscard]] auto get_connection_type() const -> std::string;

private:
  auto shutdown() -> std::shared_future<void>;

  asio::io_context &ioc_;
  std::function<void(bool)> connection_callback_;
  struct ConnectionState;
  struct StandardRequest;
  std::shared_ptr<ConnectionState> connection_;
};

} // namespace obcx::network
