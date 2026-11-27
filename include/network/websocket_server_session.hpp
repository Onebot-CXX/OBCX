#pragma once

#include "network/websocket_peer.hpp"

#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/beast/core/tcp_stream.hpp>
#include <boost/beast/websocket/stream.hpp>
#include <chrono>
#include <string_view>

namespace obcx::network {

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace websocket = beast::websocket;
using tcp = asio::ip::tcp;

// The socket executor and all session operations except send are serialized
// on the listener strand. The owner retains the session through accept/run.
class WebsocketServerSession final
    : public WebsocketPeer,
      public std::enable_shared_from_this<WebsocketServerSession> {
public:
  explicit WebsocketServerSession(tcp::socket socket);

  auto accept(std::string_view path, std::string_view access_token,
              std::chrono::milliseconds timeout) -> asio::awaitable<bool>;
  auto run(MessageHandlerFactory before_read)
      -> asio::awaitable<beast::error_code>;
  auto send(std::string message, WriteEligibility eligible)
      -> asio::awaitable<void> override;
  auto close() -> asio::awaitable<void> override;
  void stop();

private:
  auto upgrade(std::string_view path, std::string_view access_token)
      -> asio::awaitable<bool>;
  auto expire_handshake() -> asio::awaitable<void>;
  auto read_messages(MessageHandlerFactory before_read)
      -> asio::awaitable<beast::error_code>;
  static auto send_owned(std::shared_ptr<WebsocketServerSession> self,
                         std::string message, WriteEligibility eligible)
      -> asio::awaitable<void>;
  void close_socket();

  websocket::stream<beast::tcp_stream> ws_;
  asio::steady_timer handshake_timer_;
  detail::WebsocketWriteQueue write_queue_;
};

} // namespace obcx::network
