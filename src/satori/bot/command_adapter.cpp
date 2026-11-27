#include "satori/bot/command_adapter.hpp"
#include "core/command/command_detection.hpp"
#include "core/command/command_source_projector.hpp"
#include "core/runtime/message_event_ingress.hpp"
#include "satori/bot/platform_adapter.hpp"
#include "satori/bot/types.hpp"

namespace obcx::satori::bot {
namespace {
class SatoriCommandAdapter final : public core::ICommandPlatformAdapter,
                                   public core::CommandSourceProjector {
public:
  auto platform() const noexcept -> std::string_view override {
    return "satori";
  }

  auto detect(const core::MessageEnvelope &event) const
      -> std::optional<core::DetectedCommand> override {
    const auto text = core::command_detail::raw_text(event, "raw_message");
    if (text.empty() || text.front() != '/')
      return std::nullopt;
    const auto end = text.find_first_of(" \t\r\n");
    const auto token = text.substr(0, end);
    if (token.find('@') != token.npos)
      return std::nullopt; // No configured Satori command-catalog username.
    return core::command_detail::command_from_token(
        token,
        end == text.npos ? std::string_view{}
                         : std::string_view{text}.substr(end),
        {}, true);
  }

  auto valid_acl_sender(const model::BotInstallationRef &installation,
                        std::string_view sender) const -> bool override {
    try {
      detail::validate_installation(installation);
      model::detail::validate_native_identifier(sender, "Satori command sender",
                                                1024);
      return true;
    } catch (...) {
      return false;
    }
  }

  auto project_source(const core::MessageEnvelope &event,
                      const model::BotInstallationRef &installation) const
      -> model::BotOperationResult<core::CommandSourceProjection> override {
    try {
      detail::validate_installation(installation);
      if (event.source_platform != platform() ||
          event.source_bot != installation.installation_id)
        throw std::invalid_argument("Satori command installation mismatch");
      model::detail::validate_bot_wire(event.payload);
      model::detail::validate_bot_wire(event.raw);
      auto source = event.payload.at("message").get<model::MessageReceived>();
      const auto &original = event.raw.at("satori_message");
      const auto archived = original.get<model::MessageReceived>();
      const auto expected = core::raw_message_envelope_from_event(
          std::string{platform()}, installation.installation_id,
          compatibility_message(archived));
      for (const auto &[key, value] : expected.payload.items())
        if (event.payload.at(key) != value)
          throw std::invalid_argument("Satori command metadata mismatch");
      if (event.raw != expected.raw ||
          event.conversation_id != expected.conversation_id ||
          event.payload.contains("topic_id") ||
          source.message != archived.message ||
          source.message.conversation.installation != installation)
        throw std::invalid_argument("Satori command source mismatch");
      // Only the process-assigned receive time and reply observation ID may
      // differ between the compatibility archive and the normalized payload.
      const auto observation = source.reply && source.reply->reference()
                                   ? source.reply->reference()->observation_id()
                                   : std::string{};
      const model::Json normalized = platform_adapter()->normalize_message(
          installation, compatibility_message(archived), source.received_at,
          observation);
      if (event.payload.at("message") != normalized)
        throw std::invalid_argument(
            "Satori normalized command source mismatch");
      const auto &sender = std::get<model::KnownUser>(source.sender).user;
      const auto &kind = source.context.kind;
      if (kind != "group" && kind != "private")
        throw std::invalid_argument(
            "Satori command conversation is unsupported");
      obcx::command::Subject subject{
          std::string{platform()},
          event.source_bot,
          kind == "group" ? obcx::command::ConversationKind::Group
                          : obcx::command::ConversationKind::Private,
          source.context.group_id,
          std::get<model::SatoriUserId>(sender.id).id,
          std::nullopt};
      return model::BotOperationResult<core::CommandSourceProjection>::success(
          {std::move(source), std::move(subject)});
    } catch (...) {
      return model::failed_operation<core::CommandSourceProjection>(
          model::BotOperationErrorCode::InvalidRequest,
          "Satori command source is invalid");
    }
  }

  auto validate_catalog(const std::vector<core::CommandCatalogEntry> &) const
      -> std::optional<std::string> override {
    return std::nullopt;
  }
  auto supports_catalog_publication() const noexcept -> bool override {
    return false;
  }
  auto publish_catalog(core::CommandCatalogPublisher *,
                       const std::vector<core::CommandCatalogEntry> &)
      -> boost::asio::awaitable<core::CommandCatalogPublishResult> override {
    co_return core::CommandCatalogPublishResult{};
  }

  auto build_text_reply(const core::MessageEnvelope &event,
                        std::string text) const
      -> core::CommandReplyBuildResult override {
    try {
      const auto projected =
          project_source(event, {model::Platform::Satori, event.source_bot});
      if (projected.ok()) {
        const auto &message = projected.value->source.message;
        model::SendMessageRequest request{
            .target = message.conversation,
            .body = {model::RichText{model::Text{std::move(text), {}}}},
            .reply_to = message,
            .delivery = model::DeliveryPolicy::SingleMessageOnly,
            .limits = {1, 0, 0}};
        request.validate();
        return {.request = std::move(request)};
      }
    } catch (...) {
    }
    return {.code = "command_reply_scope_invalid",
            .message = "Satori command reply is invalid"};
  }
};
} // namespace

auto make_command_adapter() -> std::shared_ptr<core::ICommandPlatformAdapter> {
  return std::make_shared<SatoriCommandAdapter>();
}
} // namespace obcx::satori::bot
