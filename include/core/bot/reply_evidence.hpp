#pragma once

// Process/platform evidence seam, not an actor SDK service.
#include "core/bot/bot_events.hpp"

namespace obcx::bot::binding {
class EvidenceFactory {
public:
  static auto reply_ref(MessageRef source, MessageRef target,
                        std::string observation_id) -> ReplyRef {
    ReplyRef value{std::move(source), std::move(target),
                   std::move(observation_id)};
    value.validate();
    return value;
  }
  static auto reply_info(MessageRef source, std::optional<ReplyRef> reference,
                         std::optional<Sender> author, ReplyRelation relation,
                         ReplyAvailability availability) -> ReplyInfo {
    ReplyInfo value{std::move(source), std::move(reference), std::move(author),
                    relation, availability};
    value.validate();
    return value;
  }
};
// Verification must bind the source/target tuple to still-admitted evidence.
// A restored or factory-constructed ReplyRef is not authority for get_msg.
class ReplyEvidenceVerifier {
public:
  virtual ~ReplyEvidenceVerifier() = default;
  virtual auto admits(const ReplyRef &reply) const -> bool = 0;
};
} // namespace obcx::bot::binding
