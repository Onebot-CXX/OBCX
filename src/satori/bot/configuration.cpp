#include "satori/bot/configuration.hpp"
#include "core/bot/bot_ids.hpp"
#include "core/bot/configuration_validation.hpp"

namespace obcx::satori::configuration {
namespace cfg = core::configuration;
auto parse_connection(const toml::table &table, std::string_view path)
    -> Connection {
  static const std::unordered_set<std::string_view> keys = {
      "host",
      "port",
      "base_path",
      "use_tls",
      "access_token",
      "satori_platform",
      "self_id",
      "connect_timeout_ms",
      "action_timeout_ms",
      "heartbeat_interval_ms",
      "self_identity_refresh_interval_ms"};
  cfg::validate_keys(table, keys, path);
  Connection c;
  c.host = cfg::required_string(table, "host", path);
  c.port = cfg::required_port(table, path);
  c.base_path = cfg::required_string_value(table, "base_path", path);
  c.use_tls = cfg::required_bool(table, "use_tls", path);
  c.access_token = cfg::required_string(table, "access_token", path);
  c.satori_platform = cfg::required_string(table, "satori_platform", path);
  c.self_id = cfg::required_string(table, "self_id", path);
  c.connect_timeout = cfg::required_duration(table, "connect_timeout_ms", path);
  c.action_timeout = cfg::required_duration(table, "action_timeout_ms", path);
  c.heartbeat_interval =
      cfg::required_duration(table, "heartbeat_interval_ms", path);
  c.self_identity_refresh_interval =
      cfg::required_self_identity_refresh_interval(table, path);
  auto reject = [&](std::string_view key) {
    const auto field = std::string(path) + "." + std::string(key);
    cfg::bot_configuration_error("invalid_bot_configuration_value", field,
                                 field + " has an invalid value");
  };
  auto header_safe = [](std::string_view s) {
    for (unsigned char ch : s)
      if (ch < 0x20 || ch == 0x7f)
        return false;
    return true;
  };
  for (unsigned char ch : c.access_token)
    if (ch < 0x20 || ch > 0x7e)
      reject("access_token");
  for (unsigned char ch : c.host)
    if (ch < 0x21 || ch > 0x7e)
      reject("host");
  if (c.host.find_first_of("/\\?#@") != std::string::npos)
    reject("host");
  if (c.base_path == "/")
    c.base_path.clear();
  for (unsigned char ch : c.base_path) {
    if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
          (ch >= '0' && ch <= '9') || ch == '/' || ch == '-' || ch == '_' ||
          ch == '.'))
      reject("base_path");
  }
  if (!c.base_path.empty() &&
      (c.base_path.front() != '/' || c.base_path.back() == '/' ||
       c.base_path.find("//") != std::string::npos))
    reject("base_path");
  const std::string_view base_path = c.base_path;
  for (std::size_t start = 1; start < base_path.size();) {
    const auto end = base_path.find('/', start);
    if (base_path.substr(start, end - start) == "..")
      reject("base_path");
    if (end == std::string_view::npos)
      break;
    start = end + 1;
  }
  for (auto key : {"satori_platform", "self_id"}) {
    const auto &value =
        key == std::string_view("self_id") ? c.self_id : c.satori_platform;
    if (!header_safe(value))
      reject(key);
    try {
      obcx::bot::SatoriUserId{value}.validate();
    } catch (const std::exception &) {
      reject(key);
    }
  }
  return c;
}
} // namespace obcx::satori::configuration
