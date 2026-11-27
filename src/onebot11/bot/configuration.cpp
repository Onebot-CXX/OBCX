#include "onebot11/bot/configuration.hpp"
#include "core/bot/configuration_validation.hpp"

#include <algorithm>
#include <boost/asio/ip/address.hpp>

namespace obcx::onebot11::configuration {
namespace {
using core::configuration::bot_configuration_error;
using core::configuration::required_bool;
using core::configuration::required_duration;
using core::configuration::required_port;
using core::configuration::required_string;
using core::configuration::required_string_value;
using core::configuration::validate_keys;

auto required_listen_host(const toml::table &table, std::string_view key,
                          std::string_view path) -> std::string {
  auto host = required_string(table, key, path);
  boost::system::error_code address_error;
  // A scoped IPv6 literal can cause make_address to query a network interface.
  if (host.find_first_of(std::string_view{"%\0", 2}) != std::string::npos)
    address_error = boost::asio::error::invalid_argument;
  else
    (void)boost::asio::ip::make_address(host, address_error);
  if (address_error) {
    const auto field = std::string{path} + "." + std::string{key};
    bot_configuration_error("invalid_bot_configuration_value", field,
                            field + " must be an unscoped IP address literal");
  }
  return host;
}

// The required_string check ensures the request path is nonempty.
void validate_absolute_path(std::string_view value, std::string_view key,
                            std::string_view path) {
  if (value.front() != '/' || std::ranges::any_of(value, [](unsigned char ch) {
        return ch <= ' ' || ch == 0x7f || ch == '?' || ch == '#';
      })) {
    const auto field = std::string{path} + "." + std::string{key};
    bot_configuration_error(
        "invalid_bot_configuration_value", field,
        field +
            " must start with / and contain no whitespace, controls, ? or #");
  }
}
} // namespace

auto parse_websocket(const toml::table &table, const std::string_view path)
    -> WebSocketConnection {
  static const std::unordered_set<std::string_view> keys = {
      "host",
      "port",
      "access_token",
      "connect_timeout_ms",
      "action_timeout_ms",
      "self_identity_refresh_interval_ms"};
  validate_keys(table, keys, path);
  WebSocketConnection config;
  config.host = required_string(table, "host", path);
  config.port = required_port(table, path);
  config.access_token = required_string_value(table, "access_token", path);
  config.connect_timeout = required_duration(table, "connect_timeout_ms", path);
  config.action_timeout = required_duration(table, "action_timeout_ms", path);
  config.self_identity_refresh_interval =
      core::configuration::self_identity_refresh_interval(table, path);
  return config;
}

auto parse_reverse_websocket(const toml::table &table,
                             const std::string_view path)
    -> ReverseWebSocketConnection {
  static const std::unordered_set<std::string_view> keys = {
      "listen_host",
      "listen_port",
      "path",
      "access_token",
      "handshake_timeout_ms",
      "action_timeout_ms",
      "self_identity_refresh_interval_ms"};
  validate_keys(table, keys, path);
  auto config = ReverseWebSocketConnection{
      .listen_host = required_listen_host(table, "listen_host", path),
      .listen_port = required_port(table, "listen_port", path),
      .path = required_string(table, "path", path),
      .access_token = required_string_value(table, "access_token", path),
      .handshake_timeout =
          required_duration(table, "handshake_timeout_ms", path),
      .action_timeout = required_duration(table, "action_timeout_ms", path),
      .self_identity_refresh_interval =
          core::configuration::required_self_identity_refresh_interval(table,
                                                                       path)};
  validate_absolute_path(config.path, "path", path);
  return config;
}

auto parse_http(const toml::table &table, const std::string_view path)
    -> HttpConnection {
  static const std::unordered_set<std::string_view> keys = {
      "host",
      "port",
      "access_token",
      "use_tls",
      "connect_timeout_ms",
      "action_timeout_ms",
      "event_listen_host",
      "event_listen_port",
      "event_path",
      "event_secret",
      "event_read_timeout_ms",
      "self_identity_refresh_interval_ms"};
  validate_keys(table, keys, path);
  HttpConnection config;
  config.host = required_string(table, "host", path);
  config.port = required_port(table, path);
  config.access_token = required_string_value(table, "access_token", path);
  config.use_tls = required_bool(table, "use_tls", path);
  config.connect_timeout = required_duration(table, "connect_timeout_ms", path);
  config.action_timeout = required_duration(table, "action_timeout_ms", path);
  config.event_listen_host =
      required_listen_host(table, "event_listen_host", path);
  config.event_listen_port = required_port(table, "event_listen_port", path);
  config.event_path = required_string(table, "event_path", path);
  // Leave room in the 64 KiB header budget for the rest of the request line
  // and the headers (including Content-Type and X-Signature).
  constexpr std::size_t maximum_event_path_bytes = 8 * 1024;
  if (config.event_path.size() > maximum_event_path_bytes) {
    const auto field = std::string{path} + ".event_path";
    bot_configuration_error("invalid_bot_configuration_value", field,
                            field + " must be at most 8192 bytes");
  }
  validate_absolute_path(config.event_path, "event_path", path);
  config.event_secret = required_string_value(table, "event_secret", path);
  config.event_read_timeout =
      required_duration(table, "event_read_timeout_ms", path);
  config.self_identity_refresh_interval =
      core::configuration::self_identity_refresh_interval(table, path);
  return config;
}

} // namespace obcx::onebot11::configuration
