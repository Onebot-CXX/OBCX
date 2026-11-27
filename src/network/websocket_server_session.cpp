#include "network/websocket_server_session.hpp"

#include <boost/asio/experimental/awaitable_operators.hpp>
#include <boost/beast/core/buffers_to_string.hpp>
#include <boost/beast/core/flat_buffer.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/websocket.hpp>
#include <openssl/crypto.h>
#include <optional>
#include <utility>

namespace obcx::network {
namespace http = beast::http;
namespace {

// Percent escapes in a URL query are decoded before comparing the token.
auto query_token(std::string_view query) -> std::optional<std::string> {
  const auto hex = [](char c) {
    if (c >= '0' && c <= '9')
      return c - '0';
    if (c >= 'a' && c <= 'f')
      return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
      return c - 'A' + 10;
    return -1;
  };
  std::optional<std::string> token;
  while (!query.empty()) {
    const auto end = query.find('&');
    const auto parameter = query.substr(0, end);
    query = end == query.npos ? std::string_view{} : query.substr(end + 1);
    constexpr std::string_view key = "access_token=";
    if (!parameter.starts_with(key))
      continue;
    if (token)
      return std::nullopt;
    token.emplace();
    const auto encoded = parameter.substr(key.size());
    for (std::size_t i = 0; i < encoded.size(); ++i) {
      if (encoded[i] != '%') {
        token->push_back(encoded[i]);
        continue;
      }
      if (encoded.size() - i < 3)
        return std::nullopt;
      const int high = hex(encoded[i + 1]);
      const int low = hex(encoded[i + 2]);
      if (high < 0 || low < 0)
        return std::nullopt;
      token->push_back(static_cast<char>(high * 16 + low));
      i += 2;
    }
  }
  return token;
}

auto check_upgrade(const http::request<http::empty_body> &request,
                   std::string_view path, std::string_view access_token)
    -> std::optional<http::status> {
  const auto target = request.target();
  const auto separator = target.find('?');
  if (target.substr(0, separator) != path)
    return http::status::not_found;
  if (!access_token.empty()) {
    const auto matches = [access_token](std::string_view candidate) {
      return candidate.size() == access_token.size() &&
             CRYPTO_memcmp(candidate.data(), access_token.data(),
                           access_token.size()) == 0;
    };
    const auto auth = request.count(http::field::authorization);
    if (auth != 0) {
      const auto value = request[http::field::authorization];
      constexpr std::string_view prefix = "Bearer ";
      if (auth != 1 ||
          !beast::iequals(value.substr(0, prefix.size()), prefix) ||
          !matches(value.substr(prefix.size())))
        return http::status::unauthorized;
    } else {
      const auto token = separator == target.npos
                             ? std::nullopt
                             : query_token(target.substr(separator + 1));
      if (!token || !matches(*token))
        return http::status::unauthorized;
    }
  }
  constexpr std::string_view role = "X-Client-Role";
  if (const auto count = request.count(role);
      count != 0 && (count != 1 || request[role] != "Universal"))
    return http::status::forbidden;
  return std::nullopt;
}

} // namespace

WebsocketServerSession::WebsocketServerSession(tcp::socket socket)
    : ws_(std::move(socket)), handshake_timer_(ws_.get_executor()),
      write_queue_(
          ws_.get_executor(), 100,
          [this](const std::string &message) -> asio::awaitable<void> {
            co_await ws_.async_write(asio::buffer(message),
                                     asio::use_awaitable);
          },
          [this] { close_socket(); }) {}

auto WebsocketServerSession::accept(std::string_view path,
                                    std::string_view access_token,
                                    std::chrono::milliseconds timeout)
    -> asio::awaitable<bool> {
  using asio::experimental::awaitable_operators::operator||;
  if (!beast::get_lowest_layer(ws_).socket().is_open())
    co_return false;
  handshake_timer_.expires_after(timeout);
  // Race the whole upgrade (including writing the response) against one
  // deadline. The race joins both operations before this session can retire.
  const auto result =
      co_await (upgrade(path, access_token) || expire_handshake());
  co_return result.index() == 0 && std::get<0>(result) &&
      std::chrono::steady_clock::now() < handshake_timer_.expiry();
}

auto WebsocketServerSession::expire_handshake() -> asio::awaitable<void> {
  co_await handshake_timer_.async_wait(asio::use_awaitable);
  close_socket();
}

auto WebsocketServerSession::upgrade(std::string_view path,
                                     std::string_view access_token)
    -> asio::awaitable<bool> {
  beast::flat_buffer buffer;
  http::request_parser<http::empty_body> parser;
  try {
    co_await http::async_read_header(ws_.next_layer(), buffer, parser,
                                     asio::use_awaitable);
    const auto &request = parser.get();
    auto rejection = check_upgrade(request, path, access_token);
    // async_accept(request) takes only the header. Do not discard a body or
    // bytes pipelined before the peer has received its upgrade response.
    if (!rejection && (!parser.is_done() || buffer.size() != 0))
      rejection = http::status::bad_request;
    if (rejection) {
      http::response<http::empty_body> response(*rejection, request.version());
      response.keep_alive(false);
      response.content_length(0);
      if (*rejection == http::status::unauthorized)
        response.set(http::field::www_authenticate, "Bearer");
      co_await http::async_write(ws_.next_layer(), response,
                                 asio::use_awaitable);
      co_return false;
    }
    if (std::chrono::steady_clock::now() >= handshake_timer_.expiry())
      co_return false;
    co_await ws_.async_accept(request, asio::use_awaitable);
    co_return true;
  } catch (const beast::system_error &) {
    co_return false;
  }
}

auto WebsocketServerSession::run(MessageHandlerFactory before_read)
    -> asio::awaitable<beast::error_code> {
  using asio::experimental::awaitable_operators::operator&&;
  co_return co_await (read_messages(std::move(before_read)) &&
                      write_queue_.run());
}

auto WebsocketServerSession::read_messages(MessageHandlerFactory before_read)
    -> asio::awaitable<beast::error_code> {
  beast::error_code error = asio::error::operation_aborted;
  beast::flat_buffer buffer;
  try {
    while (ws_.is_open() && beast::get_lowest_layer(ws_).socket().is_open()) {
      auto on_read = before_read();
      co_await ws_.async_read(buffer, asio::use_awaitable);
      on_read({}, beast::buffers_to_string(buffer.data()));
      buffer.clear();
    }
  } catch (const beast::system_error &failure) {
    error = failure.code();
  } catch (...) {
    error = asio::error::fault;
  }
  stop();
  co_return error;
}

auto WebsocketServerSession::send(std::string message,
                                  WriteEligibility eligible)
    -> asio::awaitable<void> {
  return send_owned(shared_from_this(), std::move(message),
                    std::move(eligible));
}

auto WebsocketServerSession::send_owned(
    std::shared_ptr<WebsocketServerSession> self, std::string message,
    WriteEligibility eligible) -> asio::awaitable<void> {
  co_await self->write_queue_.send(std::move(message), std::move(eligible));
}

auto WebsocketServerSession::close() -> asio::awaitable<void> {
  stop();
  co_return;
}

void WebsocketServerSession::stop() {
  handshake_timer_.cancel();
  write_queue_.stop(); // Also closes the socket, including unfinished upgrades.
}

void WebsocketServerSession::close_socket() {
  beast::error_code ignored;
  beast::get_lowest_layer(ws_).socket().close(ignored);
}

} // namespace obcx::network
