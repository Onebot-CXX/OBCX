#pragma once
#include "core/bot/self_info.hpp"
#include "network/http_client.hpp"
#include "satori/adapter/element_codec.hpp"
#include <nlohmann/json.hpp>
#include <optional>
#include <variant>

namespace obcx::satori::adapter {
using Json = nlohmann::json;
inline constexpr std::size_t maximum_wire_bytes = 8 * 1024 * 1024;
using RpcResult = std::variant<Json, obcx::bot::BotOperationError>;
auto parse_rpc_response(const obcx::network::HttpResponse &) -> RpcResult;
auto transport_error(const obcx::network::HttpClientError &)
    -> obcx::bot::BotOperationError;
auto identify(std::string_view token, std::optional<std::uint64_t> sequence)
    -> Json;
enum class Opcode { Event, Ping, Pong, Identify, Ready, Meta };
struct Signal {
  Opcode op;
  Json body;
};
auto parse_signal(std::string_view) -> Signal;
auto matches_login(const Json &, std::string_view platform,
                   std::string_view self_id) -> bool;
auto matches_event_login(const Json &, std::string_view platform,
                         std::string_view self_id) -> bool;
// Unknown event types return false; login matching must precede conversion.
auto supported_event(const Json &) -> bool;

// Closed, installation-scoped RPC inputs. Content must have been serialized by
// the private element codec; no actor or SDK can submit wire parameters.
struct CreateMessage {
  obcx::bot::ConversationRef target;
  std::string content;
};
struct GetMessage {
  obcx::bot::MessageRef message;
};
struct DeleteMessage {
  obcx::bot::MessageRef message;
};
struct UpdateMessage {
  obcx::bot::MessageRef message;
  std::string content;
};
struct GetLogin {};
struct GetUser {
  obcx::bot::UserRef user;
};
struct GetGuild {
  std::string guild_id;
};
struct GetMember {
  obcx::bot::ConversationRef channel;
  obcx::bot::UserRef user;
};
struct GetChannel {
  obcx::bot::ConversationRef channel;
};
struct CreateReaction {
  obcx::bot::MessageRef message;
  std::string emoji_id;
};
struct DeleteReaction {
  obcx::bot::MessageRef message;
  std::string emoji_id;
  std::optional<obcx::bot::UserRef> user;
};
using RpcRequest =
    std::variant<CreateMessage, GetMessage, DeleteMessage, UpdateMessage,
                 GetLogin, GetUser, GetGuild, GetMember, GetChannel,
                 CreateReaction, DeleteReaction>;
struct EncodedRpc {
  std::string_view method;
  std::string body;
};
struct UserProfile {
  obcx::bot::UserRef user;
  std::optional<std::string> name;
  std::optional<std::string> nick;
  std::optional<bool> is_bot;
};
struct GuildProfile {
  std::string id;
  std::optional<std::string> name;
};
struct MemberProfile {
  UserProfile user;
  std::optional<std::string> nick;
};
struct ChannelProfile {
  obcx::bot::ConversationRef channel;
  std::optional<std::string> name;
};
using RpcValue =
    std::variant<std::monostate, std::vector<obcx::bot::MessageRef>,
                 obcx::bot::MessageReceived, obcx::bot::SelfInfo, UserProfile,
                 GuildProfile, MemberProfile, ChannelProfile>;
using DecodedRpc = obcx::bot::BotOperationResult<RpcValue>;
auto encode_rpc(const RpcRequest &, const obcx::bot::BotInstallationRef &)
    -> EncodedRpc;
auto decode_rpc(const RpcRequest &, const obcx::network::HttpResponse &,
                const obcx::bot::BotInstallationRef &,
                std::string_view platform, std::string_view self_id,
                obcx::bot::TimePoint now) -> DecodedRpc;

inline constexpr std::string_view upload_method = "upload.create";
struct MultipartUpload {
  std::string content_type;
  std::string body;
};
auto encode_upload(std::string bytes, std::string_view filename,
                   std::string_view mime_type) -> MultipartUpload;
auto decode_upload(const obcx::network::HttpResponse &)
    -> obcx::bot::BotOperationResult<std::string>;

struct LoginUpdated {
  obcx::bot::SelfInfo self;
  bool online;
};
using Event =
    std::variant<obcx::bot::MessageReceived, obcx::bot::MessageDeleted,
                 obcx::bot::MessageUpdated, LoginUpdated>;
auto ping() -> std::string;
auto ready_self(const Json &body, const obcx::bot::BotInstallationRef &,
                std::string_view platform, std::string_view self_id)
    -> std::optional<obcx::bot::SelfInfo>;
auto event_sequence(const Json &) -> std::uint64_t;
auto decode_event(const Json &, const obcx::bot::BotInstallationRef &,
                  std::string_view platform, std::string_view self_id,
                  obcx::bot::TimePoint now, const MediaRegistrar &)
    -> std::optional<Event>;
} // namespace obcx::satori::adapter
