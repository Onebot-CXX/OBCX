#pragma once

#include "core/bot/typed_operation.hpp"
#include "satori/bot/operations.hpp"

namespace obcx::satori::bot {

template <typename Request>
concept OwnedRequest = std::same_as<Request, GetUserRequest> ||
                       std::same_as<Request, GetGuildRequest> ||
                       std::same_as<Request, GetChannelRequest> ||
                       std::same_as<Request, GetGuildMemberRequest> ||
                       std::same_as<Request, UpdateMessageRequest> ||
                       std::same_as<Request, CreateReactionRequest> ||
                       std::same_as<Request, DeleteReactionRequest>;

class Client {
public:
  explicit Client(model::BotOperationGateway &gateway) : gateway_(gateway) {}

  template <OwnedRequest Request> auto execute(Request request) {
    return model::invoke(gateway_, std::move(request));
  }

private:
  model::BotOperationGateway &gateway_;
};
} // namespace obcx::satori::bot
