#include "received_media.hpp"
#include <algorithm>
#include <boost/uuid/random_generator.hpp>

namespace obcx::satori::bot::detail {
namespace {
constexpr std::size_t receipt_limit = 1024;
constexpr std::size_t receipts_per_event = 64;

auto make_uuid() -> std::array<std::uint8_t, 16> {
  const auto uuid = boost::uuids::random_generator_pure{}();
  std::array<std::uint8_t, 16> value;
  std::ranges::copy(uuid, value.begin());
  return value;
}
} // namespace

ReceivedMediaStore::ReceivedMediaStore(
    obcx::bot::BotInstallationRef installation)
    : installation_(std::move(installation)), store_uuid_(make_uuid()) {}

auto ReceivedMediaStore::stage(Pending &pending,
                               const core::SelfIdentityOrigin &origin,
                               obcx::bot::SatoriMediaId::Kind kind,
                               std::string path)
    -> std::optional<obcx::bot::MediaRef> {
  if (pending.size() >= receipts_per_event || sequence_ == UINT64_MAX)
    return std::nullopt;
  const obcx::bot::SatoriMediaId id{kind, store_uuid_, ++sequence_,
                                    make_uuid()};
  pending.emplace(id.sequence, Receipt{id, origin, std::move(path)});
  return obcx::bot::MediaRef{installation_, id};
}

void ReceivedMediaStore::commit(Pending &pending) { receipts_.merge(pending); }
void ReceivedMediaStore::trim() {
  while (receipts_.size() > receipt_limit)
    receipts_.erase(receipts_.begin());
}
void ReceivedMediaStore::discard_from(std::uint64_t first) {
  receipts_.erase(receipts_.lower_bound(first), receipts_.end());
}
void ReceivedMediaStore::clear() noexcept { receipts_.clear(); }

auto ReceivedMediaStore::resolve(const obcx::bot::MediaRef &media) const
    -> const Receipt * {
  const auto *id = std::get_if<obcx::bot::SatoriMediaId>(&media.id);
  if (media.installation != installation_ || !id ||
      id->store_uuid != store_uuid_)
    return nullptr;
  const auto found = receipts_.find(id->sequence);
  return found != receipts_.end() && found->second.id == *id ? &found->second
                                                             : nullptr;
}
} // namespace obcx::satori::bot::detail
