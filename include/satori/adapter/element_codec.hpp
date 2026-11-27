#pragma once

#include "core/bot/bot_events.hpp"

#include <cstddef>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace obcx::satori::adapter {
// Flat token stream: destruction, parsing and serialization never recurse.
struct ElementLimits {
  std::size_t bytes;
  std::size_t nodes;
  std::size_t depth;
  std::size_t attributes;
};
struct Element {
  enum class Kind { Text, Open, Close, Empty };
  Kind kind;
  std::string name;
  std::string text;
  std::map<std::string, std::string> attributes;
  // Bare attributes have value "true"; retain their spelling separately from
  // attributes whose explicit string value happens to be "true".
  std::set<std::string> valueless_attributes{};
};
auto parse_elements(std::string_view input, ElementLimits limits)
    -> std::vector<Element>;
auto serialize_elements(const std::vector<Element> &elements,
                        ElementLimits limits) -> std::string;
// Implementation limits, not installation configuration.
inline constexpr ElementLimits message_element_limits{1024 * 1024, 4096, 32,
                                                      32};
struct DecodedBody {
  obcx::bot::ReceivedBody body;
  std::optional<obcx::bot::ReplyInfo> reply;
};
// Only supplied by ingress for a matched event. A missing/refused registrar
// degrades media to non-authoritative unsupported content.
using MediaRegistrar = std::function<std::optional<obcx::bot::MediaRef>(
    obcx::bot::SatoriMediaId::Kind, std::string_view)>;
auto decode_body(std::string_view markup, const obcx::bot::MessageRef &source,
                 const MediaRegistrar &register_media) -> DecodedBody;
// One optional upload result per block; only attachments consume a URL.
auto encode_body(const obcx::bot::ConversationRef &target,
                 const obcx::bot::MessageBody &body,
                 const std::optional<obcx::bot::MessageRef> &reply,
                 const std::vector<std::optional<std::string>> &uploads)
    -> std::string;
// Asset locators are process-only; accepting the syntax does not authorize I/O.
auto valid_asset_url(std::string_view) -> bool;
auto portable_media_kind(obcx::bot::SatoriMediaId::Kind)
    -> obcx::bot::MediaKind;
} // namespace obcx::satori::adapter
