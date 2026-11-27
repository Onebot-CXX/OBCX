#pragma once

#include "core/bot/operation_registry.hpp"
#include "satori/bot/capability_ids.hpp"
#include "satori/bot/operations.hpp"

namespace obcx::satori::bot {
template <typename Visitor> void for_each_operation(Visitor visit) {
  const std::vector<std::string> dependencies{capability_ids::protocol,
                                              capability_ids::transport};
  visit(core::OperationDefinition<model::SendMessageRequest>{dependencies});
  visit(core::OperationDefinition<model::DeleteMessageRequest>{dependencies});
  visit(core::OperationDefinition<model::GetSelfRequest>{dependencies});
  visit(core::OperationDefinition<model::GetMemberRequest>{dependencies});
  visit(core::OperationDefinition<model::ResolveReplyRequest>{dependencies});
  visit(core::OperationDefinition<model::ReadMediaRequest>{dependencies});
  visit(core::OperationDefinition<model::GetCapabilitiesRequest>{dependencies});
  visit(core::OperationDefinition<GetUserRequest>{dependencies});
  visit(core::OperationDefinition<GetGuildRequest>{dependencies});
  visit(core::OperationDefinition<GetChannelRequest>{dependencies});
  visit(core::OperationDefinition<GetGuildMemberRequest>{dependencies});
  visit(core::OperationDefinition<UpdateMessageRequest>{dependencies});
  visit(core::OperationDefinition<CreateReactionRequest>{dependencies});
  visit(core::OperationDefinition<DeleteReactionRequest>{dependencies});
}

auto operation_actions() -> std::vector<model::ActionId>;
} // namespace obcx::satori::bot
