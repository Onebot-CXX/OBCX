#include "core/bot/capability_ids.hpp"
#include "satori/bot/operation_component.hpp"
#include "satori/bot/operation_definitions.hpp"
#include "satori/bot/platform_adapter.hpp"
#include "satori/bot/protocol.hpp"
#include "satori/bot/transport.hpp"

namespace obcx::satori::bot {
namespace {
namespace asio = boost::asio;
using Code = model::BotOperationErrorCode;
using Safety = model::SubmissionSafety;
template <typename T> using Result = model::BotOperationResult<T>;
using SendResult = Result<model::SendOutcome>;
using Kind = model::SatoriConversationId::Kind;
constexpr auto upload_placeholder = "https://example.invalid/satori-asset";

// Private typed RPC projection. Wire errors never carry an unredacted body.
template <typename Native, typename Public, typename Projection>
auto call(SatoriTransport &transport, adapter::RpcRequest request,
          Projection project) -> asio::awaitable<Result<Public>> {
  auto decoded = co_await transport.rpc(std::move(request));
  if (!decoded.ok())
    co_return Result<Public>::failure(std::move(*decoded.error));
  co_return Result<Public>::success(
      project(std::get<Native>(std::move(*decoded.value))));
}

auto route(const model::ConversationRef &c)
    -> const model::SatoriConversationId & {
  return std::get<model::SatoriConversationId>(c.id);
}

auto media_source(const model::MessageBlock &block)
    -> const model::MediaSource * {
  return std::visit(
      []<typename T>(const T &part) -> const model::MediaSource * {
        if constexpr (std::same_as<T, model::RichText>)
          return nullptr;
        else
          return &part.source;
      },
      block);
}

auto send_failure(Code code, const char *message) -> SendResult {
  return SendResult::success(
      model::send_failure({.code = code, .message = message}, {}, false));
}

auto display_name(const adapter::UserProfile &user)
    -> std::optional<std::string> {
  return user.nick ? user.nick : user.name;
}

class Endpoint final {
public:
  Endpoint(std::shared_ptr<SatoriProtocol> protocol,
           std::shared_ptr<SatoriTransport> transport,
           std::shared_ptr<core::ReplyEvidenceStore> evidence, bool local_files)
      : protocol_(std::move(protocol)), transport_(std::move(transport)),
        identity_(transport_->identity()), evidence_(std::move(evidence)),
        local_files_(local_files) {}

  auto execute(const model::GetSelfRequest &)
      -> asio::awaitable<Result<model::SelfInfo>> {
    co_return identity_->read();
  }

  auto execute(const model::SendMessageRequest &r)
      -> asio::awaitable<SendResult> {
    std::vector<std::optional<std::string>> uploads(r.body.size());
    for (std::size_t i = 0; i < r.body.size(); ++i) {
      if (const auto *source = media_source(r.body[i])) {
        if (!std::holds_alternative<model::BytesSource>(*source) &&
            !(local_files_ &&
              std::holds_alternative<model::LocalFile>(*source)))
          co_return send_failure(Code::UnsupportedAction,
                                 "Satori attachment source is unsupported");
        uploads[i] = upload_placeholder;
      }
    }
    std::string markup;
    try {
      // Reject unsupported markup and replies before any upload.
      markup = protocol_->encode_body(r.target, r.body, r.reply_to, uploads);
    } catch (const std::invalid_argument &) {
      co_return send_failure(Code::InvalidRequest,
                             "Satori message content is invalid or too large");
    }

    std::size_t remaining = r.limits.maximum_media_total_bytes;
    bool has_uploads = false;
    for (std::size_t i = 0; i < r.body.size(); ++i) {
      const auto *source = media_source(r.body[i]);
      if (!source)
        continue;
      has_uploads = true;
      if (remaining == 0)
        co_return send_failure(
            Code::MediaTooLarge,
            "Satori attachment exceeds the total byte limit");
      SatoriTransport::FileSource attachment;
      if (const auto *bytes = std::get_if<model::BytesSource>(source))
        attachment = *bytes;
      else
        attachment = std::get<model::LocalFile>(*source);
      if (const auto *file = std::get_if<model::File>(&r.body[i]))
        std::visit([&](auto &v) { v.metadata.filename = file->filename; },
                   attachment);
      auto uploaded = co_await transport_->upload(
          std::move(attachment),
          std::min(remaining, r.limits.maximum_media_item_bytes));
      if (!uploaded.ok()) {
        auto error = std::move(*uploaded.error);
        // Asset creation is not message submission.
        error.submission_safety = Safety::DefinitelyNotSubmitted;
        co_return SendResult::success(
            model::send_failure(std::move(error), {}, false));
      }
      remaining -= uploaded.value->bytes;
      uploads[i] = std::move(uploaded.value->url);
    }
    if (has_uploads) {
      try {
        markup = protocol_->encode_body(r.target, r.body, r.reply_to, uploads);
      } catch (const std::invalid_argument &) {
        co_return send_failure(
            Code::InvalidRequest,
            "Satori message exceeds the markup limit after upload");
      }
    }

    adapter::RpcRequest request =
        adapter::CreateMessage{r.target, std::move(markup)};
    auto decoded = co_await transport_->rpc(std::move(request));
    if (!decoded.ok())
      co_return SendResult::success(
          model::send_failure(std::move(*decoded.error), {}, false));
    auto messages =
        std::get<std::vector<model::MessageRef>>(std::move(*decoded.value));
    std::vector<model::SendOutputDetails> outputs;
    outputs.reserve(messages.size());
    for (const auto &message : messages)
      outputs.push_back({message, std::nullopt, {}});
    // Provider adapters may split one create RPC. Retain confirmed references
    // even if Koishi returns more outputs than the caller allowed.
    const auto allowed = r.delivery == model::DeliveryPolicy::SingleMessageOnly
                             ? 1U
                             : r.limits.maximum_messages;
    if (messages.size() > allowed)
      co_return SendResult::success(model::send_failure(
          {.code = Code::MalformedResponse,
           .message = "Satori sent more messages than allowed"},
          std::move(outputs), false));
    co_return SendResult::success(
        model::SendReceipt{std::move(messages), std::move(outputs)});
  }

  auto execute(const model::DeleteMessageRequest &r) {
    return call<std::monostate, model::DeleteReceipt>(
        *transport_, adapter::DeleteMessage{r.message},
        [receipt = model::DeleteReceipt{r.message}](std::monostate) {
          return receipt;
        });
  }

  auto execute(const model::GetMemberRequest &r)
      -> asio::awaitable<Result<model::MemberInfo>> {
    const auto &id = route(r.conversation);
    if (id.guild_id)
      return member(r.conversation, r.user);
    if (id.kind == Kind::Direct)
      return call<adapter::UserProfile, model::MemberInfo>(
          *transport_, adapter::GetUser{r.user},
          [conversation = r.conversation](adapter::UserProfile user) {
            return model::MemberInfo{.conversation = conversation,
                                     .user = user.user,
                                     .display_name = display_name(user),
                                     .is_bot = user.is_bot};
          });
    return no_guild();
  }

  auto execute(const model::ResolveReplyRequest &r)
      -> asio::awaitable<Result<model::ReplyInfo>> {
    const auto local = evidence_->find(r.reply);
    if (!local)
      co_return expired_reply();
    if (r.policy == model::ReplyLookupPolicy::LocalOnly || local->author())
      co_return Result<model::ReplyInfo>::success(*local);
    adapter::RpcRequest request = adapter::GetMessage{r.reply.target()};
    auto decoded = co_await transport_->rpc(std::move(request));
    const auto current = evidence_->find(r.reply);
    if (!current)
      co_return expired_reply();
    if (!decoded.ok())
      co_return Result<model::ReplyInfo>::failure(std::move(*decoded.error));
    auto target = std::get<model::MessageReceived>(std::move(*decoded.value));
    if (current->author() ||
        std::holds_alternative<model::UnknownSender>(target.sender))
      co_return Result<model::ReplyInfo>::success(*current);
    co_return Result<model::ReplyInfo>::success(
        model::binding::EvidenceFactory::reply_info(
            r.reply.source(), r.reply, std::move(target.sender),
            current->relation(), model::ReplyAvailability::AuthorKnown));
  }

  auto execute(const model::ReadMediaRequest &r) {
    return transport_->read_media(r);
  }

  auto execute(const model::GetCapabilitiesRequest &r)
      -> asio::awaitable<Result<model::ConversationCapabilities>> {
    using Operation = model::CommonOperation;
    using Media = model::MediaKind;
    using Source = model::MediaSourceKind;
    const std::vector kinds{Media::Image, Media::Animation, Media::Video,
                            Media::Audio, Media::Voice,     Media::File};
    model::ConversationCapabilities cap{
        .conversation = r.conversation,
        .operations = {Operation::Send, Operation::Delete, Operation::GetSelf,
                       Operation::ResolveReply, Operation::ReadMedia,
                       Operation::Capabilities},
        .combinations = {{model::DeliveryPolicy::SingleMessageOnly, kinds, true,
                          true, true, 1},
                         {model::DeliveryPolicy::AllowSplit, kinds, true, true,
                          true}},
        .maximum_media_total_bytes = model::detail::bot_maximum_bytes};
    const auto &id = route(r.conversation);
    if (id.guild_id || id.kind == Kind::Direct)
      cap.operations.push_back(Operation::GetMember);
    for (auto kind : kinds) {
      cap.media.push_back({kind, Source::Bytes, std::nullopt, true,
                           model::detail::bot_maximum_bytes});
      if (local_files_)
        cap.media.push_back({kind, Source::LocalFile, std::nullopt, true,
                             model::detail::bot_maximum_bytes});
    }
    co_return Result<model::ConversationCapabilities>::success(std::move(cap));
  }

  auto execute(const GetUserRequest &r) {
    return call<adapter::UserProfile, UserInfo>(
        *transport_, adapter::GetUser{r.user}, [](adapter::UserProfile user) {
          return UserInfo{std::move(user.user), std::move(user.name),
                          std::move(user.nick), user.is_bot};
        });
  }
  auto execute(const GetGuildRequest &r) {
    return call<adapter::GuildProfile, GuildInfo>(
        *transport_, adapter::GetGuild{r.guild_id},
        [installation = r.installation](adapter::GuildProfile guild) {
          return GuildInfo{installation, std::move(guild.id),
                           std::move(guild.name)};
        });
  }
  auto execute(const GetChannelRequest &r) {
    return call<adapter::ChannelProfile, ChannelInfo>(
        *transport_, adapter::GetChannel{r.channel},
        [](adapter::ChannelProfile channel) {
          return ChannelInfo{std::move(channel.channel),
                             std::move(channel.name)};
        });
  }
  auto execute(const GetGuildMemberRequest &r) {
    return member(r.channel, r.user);
  }

  auto execute(const UpdateMessageRequest &r)
      -> asio::awaitable<Result<UpdateMessageReceipt>> {
    std::string markup;
    try {
      markup = protocol_->encode_body(r.message.conversation, {r.text},
                                      std::nullopt, {std::nullopt});
    } catch (const std::invalid_argument &) {
      co_return model::failed_operation<UpdateMessageReceipt>(
          Code::InvalidRequest,
          "Satori message update content is invalid or too large");
    }
    adapter::RpcRequest request =
        adapter::UpdateMessage{r.message, std::move(markup)};
    auto updated = co_await transport_->rpc(std::move(request));
    if (!updated.ok())
      co_return Result<UpdateMessageReceipt>::failure(
          std::move(*updated.error));
    co_return Result<UpdateMessageReceipt>::success({r.message});
  }
  auto execute(const CreateReactionRequest &r) {
    return call<std::monostate, ReactionReceipt>(
        *transport_, adapter::CreateReaction{r.message, r.emoji_id},
        [receipt = ReactionReceipt{r.message, r.emoji_id, std::nullopt}](
            std::monostate) { return receipt; });
  }
  auto execute(const DeleteReactionRequest &r) {
    return call<std::monostate, ReactionReceipt>(
        *transport_, adapter::DeleteReaction{r.message, r.emoji_id, r.user},
        [receipt = ReactionReceipt{r.message, r.emoji_id, r.user}](
            std::monostate) { return receipt; });
  }

private:
  static auto no_guild() -> asio::awaitable<Result<model::MemberInfo>> {
    co_return model::failed_operation<model::MemberInfo>(
        Code::UnsupportedAction,
        "Satori channel has no guild for member lookup");
  }
  static auto expired_reply() -> Result<model::ReplyInfo> {
    return model::failed_operation<model::ReplyInfo>(
        Code::CacheUnavailable, "Satori reply evidence is unavailable");
  }
  auto member(const model::ConversationRef &channel, const model::UserRef &user)
      -> asio::awaitable<Result<model::MemberInfo>> {
    return call<adapter::MemberProfile, model::MemberInfo>(
        *transport_, adapter::GetMember{channel, user},
        [channel](adapter::MemberProfile member) {
          return model::MemberInfo{.conversation = channel,
                                   .user = member.user.user,
                                   .display_name =
                                       member.nick ? member.nick
                                                   : display_name(member.user),
                                   .is_bot = member.user.is_bot,
                                   .membership = model::Membership::Present};
        });
  }
  const std::shared_ptr<SatoriProtocol> protocol_;
  const std::shared_ptr<SatoriTransport> transport_;
  const std::shared_ptr<core::SelfIdentityCache> identity_;
  const std::shared_ptr<core::ReplyEvidenceStore> evidence_;
  const bool local_files_;
};
} // namespace

auto operation_actions() -> std::vector<model::ActionId> {
  std::vector<model::ActionId> actions;
  for_each_operation([&](const auto &definition) {
    actions.push_back(definition.description().action);
  });
  return actions;
}

SatoriOperationsComponent::SatoriOperationsComponent(
    model::BotInstallationRef installation, bool local_files)
    : local_files_(local_files),
      operations_(std::make_shared<core::OperationRegistry>(
          std::move(installation), platform_adapter())) {}

auto SatoriOperationsComponent::descriptor() const
    -> core::ComponentDescriptor {
  return {
      core::ComponentId{capability_ids::operations_component},
      {core::CapabilityId{std::string{core::bot_capability_ids::operations}}},
      capability_ids::protocol_and_transport()};
}
void SatoriOperationsComponent::install_capabilities(
    core::CapabilityRegistry &r) {
  r.install(descriptor().id, descriptor().provides.front(), operations_);
}
void SatoriOperationsComponent::prepare(const core::CapabilityRegistry &r) {
  auto protocol =
      r.get<SatoriProtocol>(core::CapabilityId{capability_ids::protocol});
  auto transport =
      r.get<SatoriTransport>(core::CapabilityId{capability_ids::transport});
  operations_->set_self_identity_cache(transport->identity());
  auto endpoint =
      std::make_shared<Endpoint>(std::move(protocol), std::move(transport),
                                 operations_->reply_evidence(), local_files_);
  for_each_operation([&](const auto &definition) {
    using Request =
        typename std::remove_cvref_t<decltype(definition)>::request_type;
    operations_->install(definition.bind([endpoint](const Request &request) {
      return endpoint->execute(request);
    }));
  });
  const std::vector<std::string> dependencies{capability_ids::protocol,
                                              capability_ids::transport};
  operations_->seal(operations_->installation(), dependencies);
}
void SatoriOperationsComponent::stop() { operations_->close(); }
} // namespace obcx::satori::bot
