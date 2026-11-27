#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <toml++/toml.hpp>

namespace obcx::onebot11::configuration {

struct WebSocketConnection {
  std::string host;
  std::uint16_t port{};
  std::string access_token;
  std::chrono::milliseconds connect_timeout{};
  std::chrono::milliseconds action_timeout{};
  std::chrono::milliseconds self_identity_refresh_interval{};

  auto operator==(const WebSocketConnection &) const -> bool = default;
};

struct ReverseWebSocketConnection {
  std::string listen_host;
  std::uint16_t listen_port;
  std::string path;
  std::string access_token;
  std::chrono::milliseconds handshake_timeout;
  std::chrono::milliseconds action_timeout;
  std::chrono::milliseconds self_identity_refresh_interval;

  auto operator==(const ReverseWebSocketConnection &) const -> bool = default;
};

struct HttpConnection {
  std::string host;
  std::uint16_t port{};
  std::string access_token;
  bool use_tls{};
  std::chrono::milliseconds connect_timeout{};
  std::chrono::milliseconds action_timeout{};
  std::string event_listen_host;
  std::uint16_t event_listen_port{};
  std::string event_path;
  std::string event_secret;
  std::chrono::milliseconds event_read_timeout{};
  std::chrono::milliseconds self_identity_refresh_interval{};

  auto operator==(const HttpConnection &) const -> bool = default;
};

[[nodiscard]] auto parse_websocket(const toml::table &table,
                                   std::string_view path)
    -> WebSocketConnection;
[[nodiscard]] auto parse_reverse_websocket(const toml::table &table,
                                           std::string_view path)
    -> ReverseWebSocketConnection;
[[nodiscard]] auto parse_http(const toml::table &table, std::string_view path)
    -> HttpConnection;

} // namespace obcx::onebot11::configuration
