#pragma once
#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <toml++/toml.hpp>

namespace obcx::satori::configuration {
struct Connection {
  std::string host;
  std::uint16_t port;
  std::string base_path;
  bool use_tls;
  std::string access_token;
  std::string satori_platform;
  std::string self_id;
  std::chrono::milliseconds connect_timeout;
  std::chrono::milliseconds action_timeout;
  std::chrono::milliseconds heartbeat_interval;
  std::chrono::milliseconds self_identity_refresh_interval;
  auto operator==(const Connection &) const -> bool = default;
};
// Process-only parser, called AFTER core::configuration has rejected inline
// credentials and resolved secret-file references, like OneBot/Telegram
// recipes.
[[nodiscard]] auto parse_connection(const toml::table &, std::string_view path)
    -> Connection;
} // namespace obcx::satori::configuration
