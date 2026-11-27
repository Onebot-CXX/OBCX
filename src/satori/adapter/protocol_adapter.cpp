#include "satori/adapter/protocol_adapter.hpp"
#include <boost/uuid/random_generator.hpp>
#include <boost/uuid/uuid_io.hpp>
#include <charconv>
#include <limits>
#include <stdexcept>

namespace obcx::satori::adapter {
namespace {
using obcx::bot::BotOperationError;
using obcx::bot::BotOperationErrorCode;
using obcx::bot::SubmissionSafety;
auto parse_bounded(std::string_view wire) -> Json {
  if (wire.size() > maximum_wire_bytes)
    throw std::invalid_argument("Satori payload exceeds byte limit");
  std::size_t tokens = 0;
  return Json::parse(wire, [&](int depth, Json::parse_event_t, Json &) {
    if (depth > 64 || ++tokens > obcx::bot::detail::bot_maximum_items)
      throw std::invalid_argument("Satori payload exceeds structural limits");
    return true;
  });
}
auto parse_retry_after(const obcx::network::HttpResponse &response)
    -> std::optional<std::chrono::milliseconds> {
  const auto header =
      response.raw_response.find(obcx::network::http::field::retry_after);
  if (header == response.raw_response.end())
    return std::nullopt;
  auto value = header->value();
  const auto first = value.find_first_not_of(" \t");
  if (first == value.npos)
    return std::nullopt;
  value = value.substr(first, value.find_last_not_of(" \t") - first + 1);
  std::uint64_t seconds{};
  const auto end = value.data() + value.size();
  const auto result = std::from_chars(value.data(), end, seconds);
  constexpr auto maximum_seconds =
      std::chrono::duration_cast<std::chrono::seconds>(
          std::chrono::milliseconds::max())
          .count();
  if (result.ec != std::errc{} || result.ptr != end ||
      seconds > static_cast<std::uint64_t>(maximum_seconds))
    return std::nullopt;
  return std::chrono::seconds{seconds};
}
} // namespace
auto parse_rpc_response(const obcx::network::HttpResponse &response)
    -> RpcResult {
  if (!response.is_success()) {
    BotOperationError error;
    error.code = BotOperationErrorCode::ProviderRejected;
    error.message = "Satori request was rejected";
    error.provider_code = std::to_string(response.status_code);
    error.retryable =
        response.status_code == 429 || response.status_code >= 500;
    // Only explicit refusal statuses establish non-submission. A server failure
    // can occur after side effects, and must never enable automatic replay.
    switch (response.status_code) {
    case 400:
    case 422:
      error.code = BotOperationErrorCode::InvalidRequest;
      error.submission_safety = SubmissionSafety::DefinitelyNotSubmitted;
      break;
    case 429:
      error.retry_after = parse_retry_after(response);
      [[fallthrough]];
    case 401:
    case 403:
    case 404:
    case 405:
    case 413:
    case 415:
      error.submission_safety = SubmissionSafety::DefinitelyNotSubmitted;
      break;
    default:
      error.submission_safety = SubmissionSafety::PossiblySubmitted;
      break;
    }
    return error;
  }
  if (response.body.empty())
    return Json(nullptr);
  try {
    return parse_bounded(response.body);
  } catch (const std::exception &) {
    BotOperationError error;
    error.code = BotOperationErrorCode::MalformedResponse;
    error.message = "Satori returned an invalid response";
    error.submission_safety = SubmissionSafety::PossiblySubmitted;
    return error;
  }
}
auto transport_error(const obcx::network::HttpClientError &failure)
    -> BotOperationError {
  BotOperationError error;
  error.code = failure.kind() == obcx::network::HttpClientErrorKind::Cancelled
                   ? BotOperationErrorCode::Cancelled
                   : BotOperationErrorCode::TransportFailure;
  error.message = "Satori request did not complete";
  error.submission_safety =
      failure.submission_state() ==
              obcx::network::HttpRequestSubmissionState::DefinitelyNotSubmitted
          ? SubmissionSafety::DefinitelyNotSubmitted
          : SubmissionSafety::PossiblySubmitted;
  error.retryable =
      failure.kind() ==
          obcx::network::HttpClientErrorKind::TransientTransportFailure ||
      failure.kind() == obcx::network::HttpClientErrorKind::Timeout;
  return error;
}
auto identify(std::string_view token, std::optional<std::uint64_t> sequence)
    -> Json {
  Json body = {{"token", token}};
  if (sequence)
    body["sn"] = *sequence;
  return {{"op", 3}, {"body", std::move(body)}};
}
auto parse_signal(std::string_view wire) -> Signal {
  auto value = parse_bounded(wire);
  if (!value.is_object() || !value.contains("op") ||
      !value["op"].is_number_integer())
    throw std::invalid_argument("Invalid Satori signal");
  const auto &opcode = value["op"];
  if (opcode.is_number_unsigned() &&
      opcode.get<std::uint64_t>() >
          static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
    throw std::invalid_argument("Unsupported Satori signal");
  const auto op = opcode.get<std::int64_t>();
  if (op < 0 || op > 5)
    throw std::invalid_argument("Unsupported Satori signal");
  auto body = value.value("body", Json(nullptr));
  const auto kind = static_cast<Opcode>(op);
  if (!body.is_object() &&
      !(body.is_null() && (kind == Opcode::Ping || kind == Opcode::Pong)))
    throw std::invalid_argument("Invalid Satori signal body");
  return {kind, std::move(body)};
}
auto matches_login(const Json &login, std::string_view platform,
                   std::string_view self_id) -> bool {
  if (!login.is_object())
    return false;
  const auto p = login.find("platform");
  if (p == login.end() || !p->is_string() || *p != platform)
    return false;
  const auto legacy_id = login.find("self_id");
  if (legacy_id != login.end() &&
      (!legacy_id->is_string() || *legacy_id != self_id))
    return false;
  const auto user = login.find("user");
  if (user == login.end())
    return legacy_id != login.end();
  if (!user->is_object())
    return false;
  const auto id = user->find("id");
  return id != user->end() && id->is_string() && *id == self_id;
}
auto matches_event_login(const Json &event, std::string_view platform,
                         std::string_view self_id) -> bool {
  if (!event.is_object())
    return false;
  const auto login = event.find("login");
  if (login == event.end() || !matches_login(*login, platform, self_id))
    return false;
  // Some Koishi releases include redundant routing fields. Reject conflicts
  // rather than allowing them to contradict the nested login.
  const auto p = event.find("platform");
  const auto id = event.find("self_id");
  return (p == event.end() || (p->is_string() && *p == platform)) &&
         (id == event.end() || (id->is_string() && *id == self_id));
}
auto supported_event(const Json &event) -> bool {
  if (!event.is_object())
    return false;
  auto type = event.find("type");
  return type != event.end() && type->is_string() &&
         (*type == "message-created" || *type == "message-deleted" ||
          *type == "message-updated" || *type == "login-updated");
}

namespace bot = obcx::bot;
namespace {
[[noreturn]] void invalid() {
  throw std::invalid_argument("Invalid Satori data");
}
void require_satori(const bot::BotInstallationRef &installation) {
  installation.validate();
  if (installation.platform != bot::Platform::Satori)
    invalid();
}
auto field(const Json &obj, std::string_view key) -> const Json * {
  if (!obj.is_object())
    invalid();
  const auto it = obj.find(key);
  return it != obj.end() && !it->is_null() ? &*it : nullptr;
}
auto string(const Json &value) -> const std::string & {
  if (!value.is_string())
    invalid();
  return value.get_ref<const std::string &>();
}
auto native_id(const Json &value) -> const std::string & {
  const auto &id = string(value);
  bot::detail::validate_native_identifier(id, "Satori identifier", 1024);
  return id;
}
auto optional_name(const Json &obj, std::string_view key,
                   std::size_t maximum = 2048) -> std::optional<std::string> {
  const auto *value = field(obj, key);
  if (!value || string(*value).empty())
    return std::nullopt;
  const auto &name = string(*value);
  bot::detail::validate_identifier(name, "Satori name", maximum);
  bot::detail::validate_utf8(name);
  return name;
}
auto user_profile(const Json &user, const bot::BotInstallationRef &installation)
    -> UserProfile {
  std::optional<bool> is_bot;
  if (auto *value = field(user, "is_bot"))
    is_bot = value->get<bool>();
  return {{installation, bot::SatoriUserId{native_id(user.at("id"))}},
          optional_name(user, "name", 1024),
          optional_name(user, "nick"),
          is_bot};
}
auto login_self(const Json &login, const bot::BotInstallationRef &installation,
                std::string_view platform, std::string_view self_id)
    -> bot::SelfInfo {
  require_satori(installation);
  if (!matches_login(login, platform, self_id))
    invalid();
  bot::SelfInfo result{{installation, bot::SatoriUserId{std::string(self_id)}},
                       std::nullopt,
                       std::nullopt};
  if (const auto *user = field(login, "user")) {
    const auto profile = user_profile(*user, installation);
    result.display_name = profile.nick ? profile.nick : profile.name;
    result.username = profile.name;
  }
  result.validate();
  return result;
}
auto online(const Json &login) -> bool {
  const auto *status = field(login, "status");
  return !status || (status->is_number_integer() && *status == 1);
}
auto conversation_id(const bot::ConversationRef &ref,
                     const bot::BotInstallationRef &installation)
    -> const bot::SatoriConversationId & {
  ref.validate();
  if (ref.installation != installation)
    invalid();
  return std::get<bot::SatoriConversationId>(ref.id);
}
auto user_id(const bot::UserRef &ref,
             const bot::BotInstallationRef &installation)
    -> const std::string & {
  ref.validate();
  if (ref.installation != installation)
    invalid();
  return std::get<bot::SatoriUserId>(ref.id).id;
}
auto message_params(const bot::MessageRef &ref,
                    const bot::BotInstallationRef &installation) -> Json {
  ref.validate();
  return {{"channel_id",
           conversation_id(ref.conversation, installation).channel_id},
          {"message_id", std::get<bot::SatoriMessageId>(ref.id).id}};
}
void check_channel(const Json &channel,
                   const bot::SatoriConversationId &target) {
  if (native_id(channel.at("id")) != target.channel_id)
    invalid();
  if (const auto *type = field(channel, "type")) {
    if (!type->is_number_integer() ||
        (*type != 0 && *type != 1 && *type != 3) ||
        (*type == 1) !=
            (target.kind == bot::SatoriConversationId::Kind::Direct))
      invalid();
  }
}
auto event_conversation(const Json &event, const Json &message,
                        const bot::BotInstallationRef &installation)
    -> bot::ConversationRef {
  require_satori(installation);
  const auto *channel = field(event, "channel");
  const auto *nested_channel = field(message, "channel");
  if (!channel)
    channel = nested_channel;
  if (!channel)
    invalid();
  const auto *kind = field(*channel, "type");
  if (!kind && nested_channel)
    kind = field(*nested_channel, "type");
  if (!kind || !kind->is_number_integer() ||
      (*kind != 0 && *kind != 1 && *kind != 3))
    invalid();
  using Kind = bot::SatoriConversationId::Kind;
  const auto *guild = field(event, "guild");
  const auto *nested_guild = field(message, "guild");
  if (!guild)
    guild = nested_guild;
  bot::SatoriConversationId route{
      *kind == 1 ? Kind::Direct : Kind::Channel, native_id(channel->at("id")),
      *kind != 1 && guild ? std::optional{native_id(guild->at("id"))}
                          : std::nullopt};
  if (nested_channel)
    check_channel(*nested_channel, route);
  if (route.kind != Kind::Direct && nested_guild &&
      native_id(nested_guild->at("id")) != route.guild_id)
    invalid();
  bot::ConversationRef result{installation, std::move(route)};
  result.validate();
  return result;
}
auto timestamp(const Json &doc, std::string_view name)
    -> std::optional<bot::TimePoint> {
  const auto *value = field(doc, name);
  if (!value)
    return std::nullopt;
  return bot::TimePoint{static_cast<std::int64_t>(
      bot::detail::bounded_unsigned(*value, INT64_MAX))};
}
auto message_ref(const Json &message, const bot::ConversationRef &target)
    -> bot::MessageRef {
  const auto &route = std::get<bot::SatoriConversationId>(target.id);
  if (const auto *channel = field(message, "channel"))
    check_channel(*channel, route);
  if (const auto *guild = field(message, "guild");
      guild && route.kind != bot::SatoriConversationId::Kind::Direct &&
      native_id(guild->at("id")) != route.guild_id)
    invalid();
  return {target, bot::SatoriMessageId{native_id(message.at("id"))}};
}
auto received_message(const Json &data, bot::MessageRef ref, const Json &event,
                      std::optional<bot::UserRef> self, bot::TimePoint now,
                      const MediaRegistrar &media, bool updated)
    -> bot::MessageReceived {
  const auto *user = field(data, "user");
  const auto *event_user = field(event, "user");
  if (!user)
    user = event_user;
  bot::Sender sender = bot::UnknownSender{};
  bot::MessageContext context;
  const auto &route = std::get<bot::SatoriConversationId>(ref.conversation.id);
  if (route.kind == bot::SatoriConversationId::Kind::Direct)
    context.kind = "private";
  else if (route.guild_id) {
    context.kind = "group";
    context.group_id = route.channel_id;
  } else
    context.kind = "channel";
  context.observed_self = std::move(self);
  const auto event_time = timestamp(event, "timestamp");
  if (updated) {
    context.edited_at = timestamp(data, "updated_at");
    if (!context.edited_at)
      context.edited_at = event_time;
  }
  if (user) {
    const auto profile = user_profile(*user, ref.conversation.installation);
    if (event_user && native_id(event_user->at("id")) !=
                          std::get<bot::SatoriUserId>(profile.user.id).id)
      invalid();
    sender = bot::KnownUser{profile.user};
    context.sender_is_bot = profile.is_bot;
    if (profile.name)
      context.sender_profile = bot::SenderProfileObservation{
          std::nullopt, std::nullopt, profile.name};
  }
  auto sent_at = timestamp(data, "created_at");
  if (!sent_at)
    sent_at = timestamp(data, "timestamp");
  if (!sent_at && !updated)
    sent_at = event_time;
  auto body = decode_body(string(data.at("content")), ref, media);
  bot::MessageReceived result{std::move(ref),
                              std::move(sender),
                              sent_at,
                              now,
                              std::move(body.body),
                              std::move(body.reply),
                              std::nullopt,
                              std::move(context),
                              {}};
  result.validate();
  return result;
}
auto malformed() -> BotOperationError {
  return {.code = BotOperationErrorCode::MalformedResponse,
          .message = "Satori returned an invalid response",
          .submission_safety = SubmissionSafety::PossiblySubmitted};
}
} // namespace

auto encode_rpc(const RpcRequest &request,
                const bot::BotInstallationRef &installation) -> EncodedRpc {
  require_satori(installation);
  Json params = Json::object();
  const auto method = std::visit(
      [&]<typename T>(const T &r) -> std::string_view {
        if constexpr (std::is_same_v<T, GetLogin>)
          return "login.get";
        else if constexpr (std::is_same_v<T, GetUser>) {
          params["user_id"] = user_id(r.user, installation);
          return "user.get";
        } else if constexpr (std::is_same_v<T, GetGuild>) {
          bot::detail::validate_native_identifier(r.guild_id, "Satori guild ID",
                                                  1024);
          params["guild_id"] = r.guild_id;
          return "guild.get";
        } else if constexpr (std::is_same_v<T, GetMember> ||
                             std::is_same_v<T, GetChannel>) {
          const auto &id = conversation_id(r.channel, installation);
          if constexpr (std::is_same_v<T, GetMember>) {
            if (!id.guild_id)
              invalid();
            params["user_id"] = user_id(r.user, installation);
          } else
            params["channel_id"] = id.channel_id;
          if (id.guild_id)
            params["guild_id"] = *id.guild_id;
          return std::is_same_v<T, GetMember> ? "guild.member.get"
                                              : "channel.get";
        } else {
          if constexpr (std::is_same_v<T, CreateMessage>) {
            const auto &id = conversation_id(r.target, installation);
            params["channel_id"] = id.channel_id;
          } else
            params = message_params(r.message, installation);
          if constexpr (std::is_same_v<T, CreateMessage> ||
                        std::is_same_v<T, UpdateMessage>) {
            if (r.content.empty())
              invalid();
            (void)parse_elements(r.content, message_element_limits);
            params["content"] = r.content;
            return std::is_same_v<T, CreateMessage> ? "message.create"
                                                    : "message.update";
          } else if constexpr (std::is_same_v<T, GetMessage>)
            return "message.get";
          else if constexpr (std::is_same_v<T, DeleteMessage>)
            return "message.delete";
          else {
            bot::detail::validate_native_identifier(r.emoji_id,
                                                    "Satori emoji ID", 1024);
            params["emoji_id"] = r.emoji_id;
            if constexpr (std::is_same_v<T, DeleteReaction>) {
              if (r.user)
                params["user_id"] = user_id(*r.user, installation);
              return "reaction.delete";
            } else
              return "reaction.create";
          }
        }
      },
      request);
  return {method, params.dump()};
}

auto decode_rpc(const RpcRequest &request,
                const obcx::network::HttpResponse &response,
                const bot::BotInstallationRef &installation,
                std::string_view platform, std::string_view self_id,
                bot::TimePoint now) -> DecodedRpc {
  auto parsed = parse_rpc_response(response);
  if (auto *error = std::get_if<BotOperationError>(&parsed))
    return DecodedRpc::failure(std::move(*error));
  const auto &doc = std::get<Json>(parsed);
  try {
    return DecodedRpc::success(std::visit(
        [&]<typename T>(const T &r) -> RpcValue {
          if constexpr (std::is_same_v<T, CreateMessage>) {
            if (!doc.is_array() || doc.empty() ||
                doc.size() > message_element_limits.nodes)
              invalid();
            std::vector<bot::MessageRef> messages;
            std::set<bot::MessageId> seen;
            for (const auto &entry : doc) {
              auto ref = message_ref(entry, r.target);
              if (!seen.insert(ref.id).second)
                invalid();
              messages.push_back(std::move(ref));
            }
            return messages;
          } else if constexpr (std::is_same_v<T, GetMessage>) {
            auto ref = message_ref(doc, r.message.conversation);
            if (ref != r.message)
              invalid();
            // A lookup is not admitted ingress; do not mint media receipts.
            return received_message(doc, std::move(ref), Json::object(),
                                    std::nullopt, now, {}, false);
          } else if constexpr (std::is_same_v<T, GetLogin>) {
            if (!online(doc))
              invalid();
            return login_self(doc, installation, platform, self_id);
          } else if constexpr (std::is_same_v<T, GetUser>) {
            auto user = user_profile(doc, installation);
            if (user.user != r.user)
              invalid();
            return user;
          } else if constexpr (std::is_same_v<T, GetGuild>) {
            if (native_id(doc.at("id")) != r.guild_id)
              invalid();
            return GuildProfile{r.guild_id, optional_name(doc, "name")};
          } else if constexpr (std::is_same_v<T, GetChannel>) {
            check_channel(doc,
                          std::get<bot::SatoriConversationId>(r.channel.id));
            return ChannelProfile{r.channel, optional_name(doc, "name")};
          } else if constexpr (std::is_same_v<T, GetMember>) {
            auto user = user_profile(doc.at("user"), installation);
            if (user.user != r.user)
              invalid();
            auto nick = optional_name(doc, "nick");
            if (!nick)
              nick = optional_name(doc, "name");
            return MemberProfile{std::move(user), std::move(nick)};
          } else {
            if (!doc.is_null())
              invalid();
            return std::monostate{};
          }
        },
        request));
  } catch (const std::exception &) {
    return DecodedRpc::failure(malformed());
  }
}

auto encode_upload(std::string bytes, std::string_view filename,
                   std::string_view mime_type) -> MultipartUpload {
  if (bytes.empty() || bytes.size() > bot::detail::bot_maximum_bytes ||
      filename.empty() || filename.size() > 1024 || mime_type.empty() ||
      mime_type.size() > 256 ||
      std::ranges::any_of(mime_type,
                          [](unsigned char c) { return c < 0x21 || c > 0x7e; }))
    invalid();
  std::string safe_filename(filename);
  for (auto &ch : safe_filename)
    if (static_cast<unsigned char>(ch) < 0x20 || ch == '\x7f' || ch == '"' ||
        ch == '\\' || ch == '/')
      ch = '_';
  std::string boundary;
  do {
    boundary = "OBCX-" +
               boost::uuids::to_string(boost::uuids::random_generator_pure{}());
  } while (bytes.find(boundary) != bytes.npos ||
           safe_filename.find(boundary) != safe_filename.npos ||
           mime_type.find(boundary) != mime_type.npos);
  auto body = "--" + boundary +
              "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"" +
              safe_filename + "\"\r\nContent-Type: " + std::string(mime_type) +
              "\r\n\r\n";
  body += bytes;
  body += "\r\n--" + boundary + "--\r\n";
  return {"multipart/form-data; boundary=" + boundary, std::move(body)};
}
auto decode_upload(const obcx::network::HttpResponse &response)
    -> bot::BotOperationResult<std::string> {
  using Result = bot::BotOperationResult<std::string>;
  auto parsed = parse_rpc_response(response);
  if (auto *error = std::get_if<BotOperationError>(&parsed))
    return Result::failure(std::move(*error));
  try {
    const auto &url = string(std::get<Json>(parsed).at("file"));
    bot::detail::validate_utf8(url);
    if (!valid_asset_url(url))
      invalid();
    return Result::success(url);
  } catch (const std::exception &) {
    return Result::failure(malformed());
  }
}

auto ping() -> std::string { return R"({"op":1,"body":{}})"; }
auto ready_self(const Json &body, const bot::BotInstallationRef &installation,
                std::string_view platform, std::string_view self_id)
    -> std::optional<bot::SelfInfo> {
  const auto &logins = body.at("logins");
  if (!logins.is_array())
    invalid();
  std::optional<bot::SelfInfo> self;
  for (const auto &login : logins) {
    if (!matches_login(login, platform, self_id))
      continue;
    if (self || !online(login))
      return std::nullopt;
    self = login_self(login, installation, platform, self_id);
  }
  return self;
}
auto event_sequence(const Json &event) -> std::uint64_t {
  const auto *sn = field(event, "sn");
  // Older Koishi serializes the same cursor as event.id, not login.sn.
  return bot::detail::bounded_unsigned(sn ? *sn : event.at("id"), UINT64_MAX);
}
auto decode_event(const Json &event,
                  const bot::BotInstallationRef &installation,
                  std::string_view platform, std::string_view self_id,
                  bot::TimePoint now, const MediaRegistrar &media)
    -> std::optional<Event> {
  if (!matches_event_login(event, platform, self_id) || !supported_event(event))
    return std::nullopt;
  const auto &type = event.at("type");
  if (type == "login-updated")
    return LoginUpdated{
        login_self(event.at("login"), installation, platform, self_id),
        online(event.at("login"))};
  const auto &data = event.at("message");
  auto ref = message_ref(data, event_conversation(event, data, installation));
  if (type == "message-deleted")
    return bot::MessageDeleted{std::move(ref), now};
  const bool updated = type == "message-updated";
  auto message = received_message(
      data, std::move(ref), event,
      bot::UserRef{installation, bot::SatoriUserId{std::string(self_id)}}, now,
      updated ? MediaRegistrar{} : media, updated);
  if (updated)
    return bot::MessageUpdated{std::move(message)};
  return message;
}
} // namespace obcx::satori::adapter
