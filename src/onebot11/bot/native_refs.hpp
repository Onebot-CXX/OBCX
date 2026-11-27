#pragma once

#include "core/bot/bot_media.hpp"
#include "core/bot/references.hpp"

#include <charconv>

namespace obcx::onebot11::bot::detail {

// Decode canonical signed decimal only at the provider/configuration boundary.
inline auto parse_native_id(std::string_view text) -> std::int64_t {
  if (text.empty() || text.size() > 20)
    throw std::invalid_argument("invalid OneBot numeric ID");
  std::int64_t id{};
  const auto end = text.data() + text.size();
  const auto [ptr, ec] = std::from_chars(text.data(), end, id);
  if (ec != std::errc{} || ptr != end || std::to_string(id) != text)
    throw std::invalid_argument("invalid OneBot numeric ID");
  return id;
}

inline auto parse_user_id(std::string_view text) -> obcx::bot::OneBotUserId {
  const obcx::bot::OneBotUserId id{parse_native_id(text)};
  id.validate();
  return id;
}

inline auto parse_conversation_id(std::string_view kind, std::string_view text)
    -> obcx::bot::OneBotConversationId {
  using Kind = obcx::bot::OneBotConversationId::Kind;
  if (kind != "group" && kind != "private")
    throw std::invalid_argument("invalid OneBot conversation kind");
  const obcx::bot::OneBotConversationId id{
      kind == "group" ? Kind::Group : Kind::Private, parse_native_id(text)};
  id.validate();
  return id;
}

inline void validate_onebot(const obcx::bot::BotInstallationRef &value) {
  value.validate();
  if (value.platform != obcx::bot::Platform::OneBot11)
    throw std::invalid_argument("expected OneBot11 installation");
}

template <class Ref> void validate_onebot(const Ref &ref) {
  ref.validate();
  if constexpr (std::same_as<Ref, obcx::bot::MessageRef>)
    validate_onebot(ref.conversation.installation);
  else
    validate_onebot(ref.installation);
}

inline auto conversation_id(const obcx::bot::ConversationRef &ref)
    -> const obcx::bot::OneBotConversationId & {
  validate_onebot(ref);
  return std::get<obcx::bot::OneBotConversationId>(ref.id);
}

inline auto media_id(const obcx::bot::MediaRef &ref)
    -> const obcx::bot::OneBotMediaId & {
  validate_onebot(ref);
  return std::get<obcx::bot::OneBotMediaId>(ref.id);
}

template <class T> auto media_as(const obcx::bot::MediaRef &ref) -> const T * {
  return std::get_if<T>(&media_id(ref));
}

inline auto native_kind(const obcx::bot::OneBotConversationId &id)
    -> std::string_view {
  return id.kind == obcx::bot::OneBotConversationId::Kind::Group ? "group"
                                                                 : "private";
}

inline auto image_locator(const obcx::bot::OneBotMediaId &id)
    -> const std::string * {
  if (const auto *v = std::get_if<obcx::bot::OneBotAttachmentMediaId>(&id);
      v && v->kind == obcx::bot::OneBotAttachmentKind::Image)
    return &v->locator;
  if (const auto *v = std::get_if<obcx::bot::OneBotForwardMediaId>(&id);
      v && v->kind == obcx::bot::OneBotAttachmentKind::Image)
    return &v->locator;
  return nullptr;
}

inline bool is_image_receipt(const obcx::bot::OneBotMediaId &id) {
  using Receipt = obcx::bot::OneBotReceivedReceiptId;
  const auto *v = std::get_if<Receipt>(&id);
  return v && (v->kind == Receipt::Kind::Image ||
               v->kind == Receipt::Kind::QueriedForwardImage);
}

} // namespace obcx::onebot11::bot::detail
