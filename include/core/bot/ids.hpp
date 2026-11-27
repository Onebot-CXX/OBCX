#pragma once

#include "core/bot/validation.hpp"

#include <charconv>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace obcx::bot {
namespace detail {

// Syntax is independent of the process's registered platforms and operations.
constexpr auto valid_bot_id(const std::string_view value) noexcept -> bool {
  if (value.empty() || value.size() > 128U) {
    return false;
  }
  for (const auto byte : value) {
    if (!((byte >= 'a' && byte <= 'z') || (byte >= '0' && byte <= '9') ||
          byte == '.' || byte == '_' || byte == '-')) {
      return false;
    }
  }
  return true;
}

inline auto checked_bot_id(const std::string_view value) -> std::string_view {
  if (!valid_bot_id(value)) {
    // Do not echo arbitrary input, which could contain credentials/controls.
    throw std::invalid_argument(
        "bot ID must contain 1..128 lowercase ASCII letters, digits, '.', "
        "'_' or '-'");
  }
  return value;
}

struct SurfaceIdTag {};
struct ActionIdTag {};

template <typename Tag> class StableBotId {
public:
  explicit StableBotId(const std::string_view value) : value_(checked(value)) {}

  [[nodiscard]] auto value() const noexcept -> const std::string & {
    return value_;
  }

  void validate() const { (void)checked(value_); }

  auto operator<=>(const StableBotId &) const = default;

private:
  static auto checked(const std::string_view value) -> std::string_view {
    return checked_bot_id(value);
  }

  std::string value_;
};

} // namespace detail

using SurfaceId = detail::StableBotId<detail::SurfaceIdTag>;
using ActionId = detail::StableBotId<detail::ActionIdTag>;

enum class Platform : std::uint8_t { OneBot11 = 1, Telegram = 2, Satori = 3 };

// Registered TOML surface names stay at the configuration boundary.
inline auto platform_from_surface(const SurfaceId &surface) -> Platform {
  if (surface.value() == "onebot11.qq")
    return Platform::OneBot11;
  if (surface.value() == "telegram.bot_api")
    return Platform::Telegram;
  if (surface.value() == "satori.v1")
    return Platform::Satori;
  throw std::invalid_argument("unsupported bot surface");
}
inline auto surface_for_platform(Platform platform) -> const SurfaceId & {
  static const SurfaceId onebot{"onebot11.qq"};
  static const SurfaceId telegram{"telegram.bot_api"};
  static const SurfaceId satori{"satori.v1"};
  switch (platform) {
  case Platform::OneBot11:
    return onebot;
  case Platform::Telegram:
    return telegram;
  case Platform::Satori:
    return satori;
  }
  throw std::invalid_argument("unsupported bot platform");
}

namespace detail {
// Match spelling supplied by the owning platform's normalization, without
// conflating numeric OneBot account IDs and Telegram usernames.
inline void validate_canonical_username(Platform platform,
                                        std::string_view username) {
  if (platform == Platform::OneBot11) {
    std::int64_t id{};
    if (!username.empty() && username.front() >= '1' &&
        username.front() <= '9') {
      const auto end = username.data() + username.size();
      const auto [ptr, ec] = std::from_chars(username.data(), end, id);
      if (ec == std::errc{} && ptr == end)
        return;
    }
  } else if (platform == Platform::Telegram && !username.empty() &&
             username.size() <= 32 &&
             username.find_first_not_of(
                 "abcdefghijklmnopqrstuvwxyz0123456789_") ==
                 std::string_view::npos) {
    return;
  }
  if (platform == Platform::Satori) {
    validate_identifier(username, "Satori username", 1024);
    validate_utf8(username);
    return;
  }
  throw std::invalid_argument("noncanonical bot username");
}
} // namespace detail

} // namespace obcx::bot

// Returning from_json supports json::get<T>() without a default identity.
NLOHMANN_JSON_NAMESPACE_BEGIN
template <typename Tag>
struct adl_serializer<obcx::bot::detail::StableBotId<Tag>> {
  using Id = obcx::bot::detail::StableBotId<Tag>;

  static void to_json(json &document, const Id &id) {
    id.validate();
    document = id.value();
  }

  static auto from_json(const json &document) -> Id {
    obcx::bot::detail::validate_bot_wire(document);
    if (!document.is_string()) {
      throw std::invalid_argument("bot ID must be a string");
    }
    return Id{document.template get_ref<const std::string &>()};
  }

  static void from_json(const json &document, Id &id) {
    id = from_json(document);
  }
};
NLOHMANN_JSON_NAMESPACE_END

namespace std {
template <typename Tag> struct hash<obcx::bot::detail::StableBotId<Tag>> {
  auto operator()(const obcx::bot::detail::StableBotId<Tag> &id) const noexcept
      -> std::size_t {
    return std::hash<std::string_view>{}(id.value());
  }
};
} // namespace std
