#include "network/websocket_client.hpp"
#include "common/logger.hpp"

#include <boost/asio/co_spawn.hpp>
#include <boost/asio/detached.hpp>
#include <boost/asio/error.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/beast/websocket/ssl.hpp>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <variant>

namespace obcx::network {
namespace ssl = asio::ssl;

struct WebsocketClient::Transport {
  using PlainStream = websocket::stream<beast::tcp_stream>;
  using SecureStream = websocket::stream<ssl::stream<beast::tcp_stream>>;
  struct TlsStream {
    explicit TlsStream(const asio::any_io_executor &executor)
        : context(make_context()), stream(executor, context) {}

    static auto make_context() -> ssl::context {
      ssl::context context{ssl::context::tls_client};
      context.set_default_verify_paths();
      return context;
    }

    ssl::context context;
    SecureStream stream;
  };

  using Stream = std::variant<PlainStream, TlsStream>;

  Transport(const asio::any_io_executor &executor, bool use_tls,
            std::chrono::milliseconds timeout)
      : stream(use_tls ? Stream(std::in_place_type<TlsStream>, executor)
                       : Stream(std::in_place_type<PlainStream>, executor)),
        resolver(executor), deadline(executor), timeout(timeout) {}

  template <class Function> decltype(auto) visit(Function &&function) {
    return std::visit(
        [&](auto &value) -> decltype(auto) {
          if constexpr (std::is_same_v<std::decay_t<decltype(value)>,
                                       TlsStream>)
            return function(value.stream);
          else
            return function(value);
        },
        stream);
  }

  auto socket() -> tcp::socket & {
    return visit([](auto &ws) -> tcp::socket & {
      return beast::get_lowest_layer(ws).socket();
    });
  }

  void finish_connect() {
    connecting = false;
    deadline.cancel();
  }

  void abort_connect() {
    finish_connect();
    resolver.cancel();
    close_socket();
  }

  void close_socket() {
    beast::error_code ignored;
    static_cast<void>(socket().close(ignored));
  }

  void check_connecting() const {
    if (!connecting)
      throw beast::system_error{asio::error::operation_aborted};
  }

  Stream stream;
  tcp::resolver resolver;
  asio::steady_timer deadline;
  std::chrono::milliseconds timeout;
  bool connecting = true;
  bool timed_out = false;
  bool closing = false;
};

WebsocketClient::WebsocketClient(asio::io_context &ioc)
    : executor_(ioc.get_executor()) {}

auto WebsocketClient::run(std::string host, std::string port,
                          std::string access_token,
                          MessageHandler on_connection,
                          MessageHandlerFactory before_read)
    -> asio::awaitable<void> {
  return run(WebsocketConnectOptions{std::move(host), std::move(port), "/",
                                     false, std::chrono::seconds{30},
                                     std::move(access_token), 16 * 1024 * 1024},
             std::move(on_connection), std::move(before_read));
}

auto WebsocketClient::run(WebsocketConnectOptions options,
                          MessageHandler on_connection,
                          MessageHandlerFactory before_read)
    -> asio::awaitable<void> {
  if (!on_connection || !before_read)
    throw std::invalid_argument(
        "WebSocket requires connection and read handlers");
  constexpr auto max_connect_timeout =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::duration::max() / 2);
  if (options.connect_timeout <= std::chrono::milliseconds::zero() ||
      options.connect_timeout > max_connect_timeout || options.target.empty() ||
      options.target.front() != '/' || options.maximum_message_bytes == 0)
    throw std::invalid_argument("Invalid WebSocket target or connect timeout");
  if (transport_)
    throw std::logic_error("WebSocket is already running");
  if (close_requested_) {
    on_connection(asio::error::operation_aborted, "");
    co_return;
  }

  const auto executor = co_await asio::this_coro::executor;
  const auto scheme = options.use_tls ? "wss" : "ws";
  beast::error_code failure;
  try {
    auto transport = std::make_shared<Transport>(executor, options.use_tls,
                                                 options.connect_timeout);
    transport_ = transport;
    transport->deadline.expires_after(transport->timeout);
    transport->deadline.async_wait([transport](beast::error_code error) {
      if (!error && transport->connecting) {
        transport->timed_out = true;
        transport->abort_connect();
      }
    });

    auto host = options.host;
    if (host.size() >= 2 && host.front() == '[' && host.back() == ']')
      host = host.substr(1, host.size() - 2);
    const auto endpoints = co_await transport->resolver.async_resolve(
        host, options.port, asio::use_awaitable);
    transport->check_connecting();

    auto run_stream = [&](auto &ws) -> asio::awaitable<void> {
      if constexpr (std::is_same_v<std::decay_t<decltype(ws)>,
                                   Transport::SecureStream>) {
        auto &tls = ws.next_layer();
        tls.set_verify_mode(ssl::verify_peer);
        tls.set_verify_callback(ssl::host_name_verification(host));

        // SNI carries DNS names, not IP address literals.
        beast::error_code address_error;
        static_cast<void>(asio::ip::make_address(host, address_error));
        if (address_error &&
            SSL_set_tlsext_host_name(tls.native_handle(), host.c_str()) != 1)
          throw beast::system_error{{static_cast<int>(ERR_get_error()),
                                     asio::error::get_ssl_category()},
                                    "Could not set WebSocket TLS server name"};
      }

      co_await beast::get_lowest_layer(ws).async_connect(endpoints,
                                                         asio::use_awaitable);
      transport->check_connecting();
      if constexpr (std::is_same_v<std::decay_t<decltype(ws)>,
                                   Transport::SecureStream>) {
        co_await ws.next_layer().async_handshake(ssl::stream_base::client,
                                                 asio::use_awaitable);
        transport->check_connecting();
      }

      auto host_header =
          host.find(':') != std::string::npos ? '[' + host + ']' : options.host;
      if (options.port != (options.use_tls ? "443" : "80"))
        host_header += ':' + options.port;
      ws.read_message_max(options.maximum_message_bytes);
      ws.set_option(websocket::stream_base::decorator(
          [token = std::move(options.access_token)](
              websocket::request_type &request) mutable {
            if (token && !token->empty()) {
              request.set(beast::http::field::authorization,
                          "Bearer " + *token);
              token.reset();
            }
            request.set(beast::http::field::user_agent, "OBCX-Framework");
          }));
      co_await ws.async_handshake(host_header, options.target,
                                  asio::use_awaitable);
      transport->check_connecting();
      transport->finish_connect();

      OBCX_DEBUG("WebSocket connected to {}://{}:{}", scheme, options.host,
                 options.port);
      start_writer(transport);
      on_connection({}, "");

      beast::flat_buffer buffer;
      while (ws.is_open() && !transport->closing) {
        buffer.clear();
        auto on_read = before_read();
        if (!on_read)
          throw std::invalid_argument(
              "WebSocket read handler must be nonempty");
        co_await ws.async_read(buffer, asio::use_awaitable);
        if (!transport->closing)
          on_read({}, beast::buffers_to_string(buffer.data()));
      }
    };
    co_await transport->visit(run_stream);
  } catch (const beast::system_error &error) {
    failure = transport_ && transport_->timed_out
                  ? beast::error_code{beast::error::timeout}
                  : error.code();
    OBCX_DEBUG("WebSocket {}://{}:{} closed: {}", scheme, options.host,
               options.port, failure.message());
  } catch (const std::exception &error) {
    failure = asio::error::fault;
    OBCX_ERROR("WebSocket {}://{}:{} failed: {}", scheme, options.host,
               options.port, error.what());
  }

  stop_writer();
  if (auto transport = std::exchange(transport_, nullptr);
      transport && !transport->closing)
    transport->abort_connect();
  // The owner reports disconnects once per outage from this error code.
  if (failure)
    on_connection(failure, "");
}

namespace {

auto send_guarded(std::shared_ptr<detail::WebsocketWriteQueue> queue,
                  std::string message,
                  WebsocketClient::WriteEligibility eligible)
    -> asio::awaitable<void> {
  if (!queue) {
    throw boost::system::system_error{asio::error::operation_aborted};
  }
  co_await queue->send(std::move(message), std::move(eligible));
}

} // namespace

auto WebsocketClient::send(std::string message, WriteEligibility eligible)
    -> asio::awaitable<void> {
  if (!eligible) {
    throw std::invalid_argument("WebSocket write eligibility is required");
  }
  auto self = shared_from_this();
  auto queue = [this] {
    std::scoped_lock lock(write_queue_mutex_);
    return write_queue_;
  }();
  // The queued item retains the client even if its caller cancels. Dequeue or
  // stop/drain releases this lease; it is not kept by the idle queue itself.
  return send_guarded(std::move(queue), std::move(message),
                      [self = std::move(self), eligible = std::move(eligible)] {
                        return eligible();
                      });
}

auto WebsocketClient::close() -> asio::awaitable<void> {
  if (std::exchange(close_requested_, true))
    co_return;
  const auto transport = transport_;
  if (!transport)
    co_return;
  transport->closing = true;
  stop_writer();
  if (transport->connecting) {
    transport->abort_connect();
    co_return;
  }
  try {
    // Bound the close handshake even if Beast is waiting on an active write.
    transport->deadline.expires_after(transport->timeout);
    transport->deadline.async_wait([transport](beast::error_code error) {
      if (!error)
        transport->close_socket();
    });
    const auto close_stream = [](auto &ws) -> asio::awaitable<void> {
      if (ws.is_open())
        co_await ws.async_close(websocket::close_code::normal,
                                asio::use_awaitable);
    };
    co_await transport->visit(close_stream);
  } catch (const beast::system_error &error) {
    if (error.code() != websocket::error::closed) {
      OBCX_ERROR("WebSocket close error: {}", error.what());
    }
  } catch (const std::exception &error) {
    OBCX_ERROR("WebSocket close failed: {}", error.what());
  }
  transport->deadline.cancel();
  transport->close_socket();
}

void WebsocketClient::abort() {
  close_requested_ = true;
  if (const auto transport = transport_) {
    transport->closing = true;
    transport->abort_connect();
  }
  stop_writer();
}

void WebsocketClient::start_writer(std::shared_ptr<Transport> transport) {
  const auto executor = transport->deadline.get_executor();
  auto queue = std::make_shared<detail::WebsocketWriteQueue>(
      executor, 100,
      [transport](const std::string &message) -> asio::awaitable<void> {
        if (transport->closing)
          throw beast::system_error{asio::error::operation_aborted};
        co_await transport->visit([&message](auto &ws) {
          return ws.async_write(asio::buffer(message), asio::use_awaitable);
        });
        OBCX_DEBUG("WebSocket message sent: bytes={}", message.size());
      },
      [transport] {
        // Let the closing handshake finish rather than cancelling its socket.
        if (!transport->closing) {
          beast::error_code ignored;
          static_cast<void>(transport->socket().cancel(ignored));
        }
      });
  {
    std::scoped_lock lock(write_queue_mutex_);
    write_queue_ = queue;
  }
  asio::co_spawn(
      executor,
      [queue = std::move(queue)]() -> asio::awaitable<void> {
        co_await queue->run();
      },
      asio::detached);
}

void WebsocketClient::stop_writer() {
  auto queue = [this] {
    std::scoped_lock lock(write_queue_mutex_);
    return std::exchange(write_queue_, nullptr);
  }();
  if (queue) {
    queue->stop();
  }
}

} // namespace obcx::network
