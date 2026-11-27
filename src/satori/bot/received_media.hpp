#pragma once

#include "core/bot/self_identity_cache.hpp"
#include "satori/adapter/element_codec.hpp"

#include <map>

namespace obcx::satori::bot::detail {
// Process-only. The connection manager holds its authority lock throughout
// staging, publication and lookup. The store never accepts an actor URL.
class ReceivedMediaStore final {
public:
  struct Receipt {
    obcx::bot::SatoriMediaId id;
    core::SelfIdentityOrigin origin;
    std::string path;
  };
  using Pending = std::map<std::uint64_t, Receipt>;

  explicit ReceivedMediaStore(obcx::bot::BotInstallationRef installation);
  auto stage(Pending &, const core::SelfIdentityOrigin &,
             obcx::bot::SatoriMediaId::Kind, std::string path)
      -> std::optional<obcx::bot::MediaRef>;
  void commit(Pending &);
  void trim();
  void discard_from(std::uint64_t first);
  void clear() noexcept;
  [[nodiscard]] auto resolve(const obcx::bot::MediaRef &) const
      -> const Receipt *;

private:
  const obcx::bot::BotInstallationRef installation_;
  const std::array<std::uint8_t, 16> store_uuid_;
  std::uint64_t sequence_{};
  Pending receipts_;
};
} // namespace obcx::satori::bot::detail
