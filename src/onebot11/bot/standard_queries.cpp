#include "native_refs.hpp"
#include "standard_query_codec.hpp"

#include "standard_service_codec.hpp"

#include <initializer_list>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace obcx::onebot11::bot::standard {
namespace detail {
// Borrowed-only access lets native encoding retain its caller's single ledger.
// No selector export/copy or independently reset budget is involved.
class QuerySelectorAccess final {
public:
  static auto message_id(const MessageSelector &value) noexcept
      -> std::int32_t {
    return value.message_id_;
  }
  static auto resource(const ForwardSelector &value) noexcept
      -> const std::string & {
    return value.resource_id_;
  }
};
} // namespace detail
namespace {
namespace bot_model = obcx::bot;
using Json = detail::QueryJson;

[[noreturn]] void malformed() {
  throw std::invalid_argument("invalid standard query value");
}
[[noreturn]] void exceeded() {
  throw std::invalid_argument("standard query value exceeds bound");
}
void installation(const bot_model::BotInstallationRef &value) {
  value.validate();
  if (value.platform != obcx::bot::Platform::OneBot11)
    malformed();
}

// Bot-style accounting: every tree node, string and object key is charged,
// including unknown fields. The entire retained projection is preflighted in
// that SAME budget before allocation. DTO fields have no hypothetical JSON
// keys; wire/framing accounting is separate. Each representation has root depth
// zero.
class QueryBudget {
public:
  explicit QueryBudget(const ValueLimits &limits) : limits_(limits) {
    limits.validate();
  }
  void bytes(std::size_t count) {
    if (count > limits_.maximum_bytes - bytes_ ||
        count > bot_model::detail::bot_maximum_bytes - bytes_)
      exceeded();
    bytes_ += count;
  }
  void node(std::size_t depth) {
    if (depth > limits_.maximum_depth || depth > 32 ||
        nodes_ == limits_.maximum_nodes ||
        nodes_ == bot_model::detail::bot_maximum_items)
      exceeded();
    ++nodes_;
  }
  void text_size(std::size_t size) {
    if (size > limits_.maximum_text_bytes)
      exceeded();
    bytes(size);
  }
  void text(std::string_view value) {
    text_size(value.size());
    bot_model::detail::validate_utf8(value);
  }
  void inspect(const Json &value, std::size_t depth = 0) {
    node(depth);
    if (value.is_string()) {
      text(value.get_ref<const std::string &>());
    } else if (value.is_structured()) {
      for (auto it = value.begin(); it != value.end(); ++it) {
        if (value.is_object())
          text(it.key());
        inspect(it.value(), depth + 1);
      }
    } else if (value.is_binary() || value.is_discarded()) {
      malformed();
    }
  }
  void scope(const bot_model::BotInstallationRef &value, std::size_t depth) {
    node(depth);
    node(depth + 1);
    text(value.installation_id);
    node(depth + 1);
  }
  template <class Ref> void reference(const Ref &value, std::size_t depth) {
    node(depth);
    scope(value.installation, depth + 1);
    node(depth + 1);
  }

  void native_reference(const bot_model::BotInstallationRef &value,
                        std::int64_t id, std::size_t depth) {
    if (id <= 0)
      malformed();
    node(depth);
    scope(value, depth + 1);
    node(depth + 1);
  }

private:
  const ValueLimits &limits_;
  std::size_t bytes_{};
  std::size_t nodes_{};
};

// Charge borrowed values before validation and before copying the output.
// The same ledger later charges retained/generated values.
void preflight_selector(const bot_model::BotInstallationRef &scope,
                        QueryBudget &budget, std::size_t depth) {
  budget.node(depth);
  budget.scope(scope, depth + 1);
  budget.node(depth + 1);
}
void preflight_selector(const bot_model::BotInstallationRef &scope,
                        std::string_view resource, QueryBudget &budget,
                        std::size_t depth) {
  preflight_selector(scope, budget, depth);
  budget.text(resource);
}
void preflight_request(const GetStrangerInfoParameters &p,
                       QueryBudget &budget) {
  budget.node(0);
  budget.reference(p.user, 1);
  budget.node(1); // no_cache
}
void preflight_request(const GetFriendListParameters &p, QueryBudget &budget) {
  budget.node(0);
  budget.scope(p.installation, 1);
}
void preflight_request(const GetGroupInfoParameters &p, QueryBudget &budget) {
  budget.node(0);
  budget.reference(p.group, 1);
  budget.node(1); // no_cache
}
void preflight_request(const GetGroupHonorInfoParameters &p,
                       QueryBudget &budget) {
  budget.node(0);
  budget.reference(p.group, 1);
  budget.node(1); // type
}
void preflight_request(const GetGroupListParameters &p, QueryBudget &budget) {
  budget.node(0);
  budget.scope(p.installation, 1);
}
void preflight_request(const GetGroupMemberInfoParameters &p,
                       QueryBudget &budget) {
  budget.node(0);
  budget.reference(p.group, 1);
  budget.reference(p.user, 1);
  budget.node(1); // no_cache
}
void preflight_request(const GetGroupMemberListParameters &p,
                       QueryBudget &budget) {
  budget.node(0);
  budget.reference(p.group, 1);
}
void preflight_parameters(QueryBudget &budget,
                          std::initializer_list<std::string_view> keys) {
  budget.node(0);
  for (const auto key : keys) {
    budget.text(key); // Actual generated native JSON keys, not DTO field names.
    budget.node(1);
  }
}

auto field(const Json &object, std::string_view key) -> const Json & {
  if (!object.is_object())
    malformed();
  const auto it = object.find(key);
  if (it == object.end())
    malformed();
  return *it;
}
auto text(const Json &object, std::string_view key) -> const std::string & {
  const auto &value = field(object, key);
  if (!value.is_string())
    malformed();
  return value.get_ref<const std::string &>();
}
auto integer(const Json &object, std::string_view key) -> std::int64_t {
  const auto &value = field(object, key);
  if (!value.is_number_integer() ||
      (value.is_number_unsigned() &&
       value.get<std::uint64_t>() > std::uint64_t{INT64_MAX}))
    malformed();
  return value.get<std::int64_t>();
}
auto int32(const Json &object, std::string_view key) -> std::int32_t {
  const auto value = integer(object, key);
  if (value < INT32_MIN || value > INT32_MAX)
    malformed();
  return static_cast<std::int32_t>(value);
}
auto boolean(const Json &object, std::string_view key) -> bool {
  const auto &value = field(object, key);
  if (!value.is_boolean())
    malformed();
  return value.get<bool>();
}
auto sex(const Json &object, std::string_view key) -> Sex {
  const auto &value = field(object, key);
  if (value == "male")
    return Sex::Male;
  if (value == "female")
    return Sex::Female;
  if (value == "unknown")
    return Sex::Unknown;
  malformed();
}
auto honor_kind(HonorKind value) -> std::string_view {
  switch (value) {
  case HonorKind::Talkative:
    return "talkative";
  case HonorKind::Performer:
    return "performer";
  case HonorKind::Legend:
    return "legend";
  case HonorKind::StrongNewbie:
    return "strong_newbie";
  case HonorKind::Emotion:
    return "emotion";
  case HonorKind::All:
    return "all";
  }
  malformed();
}
auto role(const Json &object, std::string_view key) -> GroupRole {
  const auto &value = field(object, key);
  if (value == "owner")
    return GroupRole::Owner;
  if (value == "admin")
    return GroupRole::Administrator;
  if (value == "member")
    return GroupRole::Member;
  malformed();
}
void array(const Json &value) {
  if (!value.is_array())
    malformed();
}

template <class Read>
auto optional(const Json &object, std::string_view key, Read read)
    -> std::optional<std::remove_cvref_t<decltype(read(object, key))>> {
  if (!object.is_object())
    malformed();
  if (!object.contains(key))
    return std::nullopt;
  return read(object, key);
}

auto native_id(const bot_model::UserRef &ref) -> std::int64_t {
  obcx::onebot11::bot::detail::validate_onebot(ref);
  return std::get<bot_model::OneBotUserId>(ref.id).id;
}
auto native_id(const bot_model::ConversationRef &ref) -> std::int64_t {
  const auto &id = obcx::onebot11::bot::detail::conversation_id(ref);
  if (id.kind != bot_model::OneBotConversationId::Kind::Group)
    malformed();
  return id.id;
}
void member_scope(const bot_model::ConversationRef &group,
                  const bot_model::UserRef &user) {
  if (group.installation != user.installation)
    malformed();
}
auto user(const Json &value, const bot_model::BotInstallationRef &scope)
    -> bot_model::UserRef {
  const auto id = integer(value, "user_id");
  if (id <= 0)
    malformed();
  bot_model::UserRef result{scope, bot_model::OneBotUserId{id}};
  return result;
}
auto group(const Json &value, const bot_model::BotInstallationRef &scope)
    -> bot_model::ConversationRef {
  const auto id = integer(value, "group_id");
  if (id <= 0)
    malformed();
  bot_model::ConversationRef result{
      scope, bot_model::OneBotConversationId{
                 bot_model::OneBotConversationId::Kind::Group, id}};
  return result;
}
auto group_info(const Json &value, const bot_model::BotInstallationRef &scope)
    -> GroupInfo {
  return {group(value, scope), text(value, "group_name"),
          int32(value, "member_count"), int32(value, "max_member_count")};
}
auto member_fields(const Json &v) -> MemberFields {
  return {text(v, "nickname"),
          text(v, "card"),
          sex(v, "sex"),
          int32(v, "age"),
          text(v, "area"),
          int32(v, "join_time"),
          int32(v, "last_sent_time"),
          text(v, "level"),
          role(v, "role"),
          boolean(v, "unfriendly"),
          text(v, "title"),
          int32(v, "title_expire_time"),
          boolean(v, "card_changeable")};
}
auto listed_member_fields(const Json &v) -> ListedMemberFields {
  return {optional(v, "nickname", text),
          optional(v, "card", text),
          optional(v, "sex", sex),
          optional(v, "age", int32),
          optional(v, "area", text),
          optional(v, "join_time", int32),
          optional(v, "last_sent_time", int32),
          optional(v, "level", text),
          optional(v, "role", role),
          optional(v, "unfriendly", boolean),
          optional(v, "title", text),
          optional(v, "title_expire_time", int32),
          optional(v, "card_changeable", boolean)};
}
// No retained payload is constructed until these projection passes complete.
void project_text(const Json &value, std::string_view key, QueryBudget &budget,
                  std::size_t depth) {
  budget.node(depth);
  budget.text(text(value, key));
}
void project_user(const Json &value, const bot_model::BotInstallationRef &scope,
                  QueryBudget &budget, std::size_t depth) {
  budget.native_reference(scope, integer(value, "user_id"), depth);
}
void project_group(const Json &value,
                   const bot_model::BotInstallationRef &scope,
                   QueryBudget &budget, std::size_t depth) {
  budget.native_reference(scope, integer(value, "group_id"), depth);
}
void project_group_info(const Json &value,
                        const bot_model::BotInstallationRef &scope,
                        QueryBudget &budget, std::size_t depth) {
  budget.node(depth);
  project_group(value, scope, budget, depth + 1);
  project_text(value, "group_name", budget, depth + 1);
  for (auto key : {"member_count", "max_member_count"}) {
    (void)int32(value, key);
    budget.node(depth + 1);
  }
}
void project_honor_entry(const Json &value,
                         const bot_model::BotInstallationRef &scope,
                         QueryBudget &budget, std::size_t depth, bool current) {
  budget.node(depth);
  project_user(value, scope, budget, depth + 1);
  project_text(value, "nickname", budget, depth + 1);
  project_text(value, "avatar", budget, depth + 1);
  if (current) {
    (void)int32(value, "day_count");
    budget.node(depth + 1);
  } else {
    project_text(value, "description", budget, depth + 1);
  }
}
auto honor_list(const Json &data, std::string_view key,
                const bot_model::BotInstallationRef &scope)
    -> std::optional<std::vector<HonorEntry>> {
  if (!data.contains(key))
    return std::nullopt;
  const auto &values = field(data, key);
  std::vector<HonorEntry> result;
  result.reserve(values.size());
  for (const auto &entry : values)
    result.push_back(
        {user(entry, scope), text(entry, "nickname"),
         detail::SensitiveValueFactory::text(text(entry, "avatar")),
         text(entry, "description")});
  return result;
}
void project_member_fields(const Json &value, QueryBudget &budget,
                           std::size_t depth, bool incomplete) {
  budget.node(depth);
  for (auto key : {"nickname", "card", "area", "level", "title"})
    if (!incomplete || value.contains(key))
      project_text(value, key, budget, depth + 1);
  for (auto key : {"age", "join_time", "last_sent_time", "title_expire_time"})
    if (!incomplete || value.contains(key)) {
      (void)int32(value, key);
      budget.node(depth + 1);
    }
  for (auto key : {"unfriendly", "card_changeable"})
    if (!incomplete || value.contains(key)) {
      (void)boolean(value, key);
      budget.node(depth + 1);
    }
  if (!incomplete || value.contains("sex")) {
    (void)sex(value, "sex");
    budget.node(depth + 1);
  }
  if (!incomplete || value.contains("role")) {
    (void)role(value, "role");
    budget.node(depth + 1);
  }
}
} // namespace

MessageSelector::MessageSelector(bot_model::BotInstallationRef scope,
                                 std::int32_t id)
    : installation_(std::move(scope)), message_id_(id) {}
auto MessageSelector::installation() const noexcept
    -> const bot_model::BotInstallationRef & {
  return installation_;
}
ForwardSelector::ForwardSelector(bot_model::BotInstallationRef scope,
                                 std::string id)
    : installation_(std::move(scope)), resource_id_(std::move(id)) {}
auto ForwardSelector::installation() const noexcept
    -> const bot_model::BotInstallationRef & {
  return installation_;
}
auto QuerySelectors::import_message(const bot_model::BotInstallationRef &scope,
                                    std::int32_t id, const ValueLimits &limits)
    -> MessageSelector {
  QueryBudget budget{limits};
  preflight_selector(scope, budget, 0); // borrowed arguments
  preflight_selector(scope, budget,
                     0); // retained selector, including scope copy
  installation(scope);
  return MessageSelector{scope, id};
}
auto QuerySelectors::export_message(const MessageSelector &value,
                                    const ValueLimits &limits) -> std::int32_t {
  QueryBudget budget{limits};
  preflight_selector(value.installation_, budget, 0);
  budget.node(0); // retained scalar; export does not copy the scope
  installation(value.installation_);
  return value.message_id_;
}
auto QuerySelectors::import_forward(const bot_model::BotInstallationRef &scope,
                                    std::string_view id,
                                    const ValueLimits &limits)
    -> ForwardSelector {
  QueryBudget budget{limits};
  preflight_selector(scope, id, budget, 0); // borrowed arguments
  preflight_selector(scope, id, budget,
                     0); // retained scope and resource copies
  installation(scope);
  return ForwardSelector{scope, std::string{id}};
}
auto QuerySelectors::export_forward(const ForwardSelector &value,
                                    const ValueLimits &limits) -> std::string {
  QueryBudget budget{limits};
  preflight_selector(value.installation_, value.resource_id_, budget, 0);
  budget.node(0);
  budget.text(value.resource_id_); // retained string; scope remains borrowed
  installation(value.installation_);
  return value.resource_id_;
}

namespace detail {
auto encode_get_msg(const GetMessageParameters &p,
                    const bot_model::BotInstallationRef &expected,
                    const ValueLimits &limits) -> Json {
  QueryBudget budget{limits};
  budget.node(0);
  preflight_selector(p.message.installation(), budget, 1);
  budget.scope(expected, 0);
  preflight_parameters(budget, {"message_id"});
  installation(expected);
  if (p.message.installation() != expected)
    malformed();
  auto result = Json::object();
  result.emplace("message_id", QuerySelectorAccess::message_id(p.message));
  return result;
}
auto encode_get_forward_msg(const GetForwardMessageParameters &p,
                            const bot_model::BotInstallationRef &expected,
                            const ValueLimits &limits) -> Json {
  QueryBudget budget{limits};
  const auto &resource = QuerySelectorAccess::resource(p.forward);
  budget.node(0);
  preflight_selector(p.forward.installation(), resource, budget, 1);
  budget.scope(expected, 0);
  preflight_parameters(budget, {"id"});
  budget.text(resource); // Actual generated JSON string, before its only copy.
  installation(expected);
  if (p.forward.installation() != expected)
    malformed();
  auto result = Json::object();
  result.emplace("id", resource);
  return result;
}
auto encode_get_stranger_info(const GetStrangerInfoParameters &p,
                              const ValueLimits &limits) -> Json {
  QueryBudget budget{limits};
  preflight_request(p, budget);
  preflight_parameters(budget, {"user_id", "no_cache"});
  const auto id = native_id(p.user);
  auto result = Json::object();
  result.emplace("user_id", id);
  result.emplace("no_cache", p.no_cache);
  return result;
}
auto encode_get_friend_list(const GetFriendListParameters &p,
                            const ValueLimits &limits) -> Json {
  QueryBudget budget{limits};
  preflight_request(p, budget);
  preflight_parameters(budget, {});
  installation(p.installation);
  return Json::object();
}
auto encode_get_group_info(const GetGroupInfoParameters &p,
                           const ValueLimits &limits) -> Json {
  QueryBudget budget{limits};
  preflight_request(p, budget);
  preflight_parameters(budget, {"group_id", "no_cache"});
  const auto id = native_id(p.group);
  auto result = Json::object();
  result.emplace("group_id", id);
  result.emplace("no_cache", p.no_cache);
  return result;
}
auto encode_get_group_honor_info(const GetGroupHonorInfoParameters &p,
                                 const ValueLimits &limits) -> Json {
  QueryBudget budget{limits};
  preflight_request(p, budget);
  const auto type = honor_kind(p.type);
  preflight_parameters(budget, {"group_id", "type"});
  budget.text(type);
  const auto id = native_id(p.group);
  auto result = Json::object();
  result.emplace("group_id", id);
  result.emplace("type", type);
  return result;
}
auto encode_get_group_list(const GetGroupListParameters &p,
                           const ValueLimits &limits) -> Json {
  QueryBudget budget{limits};
  preflight_request(p, budget);
  preflight_parameters(budget, {});
  installation(p.installation);
  return Json::object();
}
auto encode_get_group_member_info(const GetGroupMemberInfoParameters &p,
                                  const ValueLimits &limits) -> Json {
  QueryBudget budget{limits};
  preflight_request(p, budget);
  preflight_parameters(budget, {"group_id", "user_id", "no_cache"});
  member_scope(p.group, p.user);
  const auto group_id = native_id(p.group);
  const auto user_id = native_id(p.user);
  auto result = Json::object();
  result.emplace("group_id", group_id);
  result.emplace("user_id", user_id);
  result.emplace("no_cache", p.no_cache);
  return result;
}
auto encode_get_group_member_list(const GetGroupMemberListParameters &p,
                                  const ValueLimits &limits) -> Json {
  QueryBudget budget{limits};
  preflight_request(p, budget);
  preflight_parameters(budget, {"group_id"});
  const auto id = native_id(p.group);
  auto result = Json::object();
  result.emplace("group_id", id);
  return result;
}

auto decode_get_stranger_info(const Json &data,
                              const GetStrangerInfoParameters &p,
                              const ValueLimits &limits) -> StrangerInfo {
  QueryBudget budget{limits};
  preflight_request(p, budget);
  budget.inspect(data);
  const auto expected = native_id(p.user);
  if (integer(data, "user_id") != expected)
    malformed();
  budget.node(0);
  project_user(data, p.user.installation, budget, 1);
  project_text(data, "nickname", budget, 1);
  (void)sex(data, "sex");
  budget.node(1);
  (void)int32(data, "age");
  budget.node(1);
  return {user(data, p.user.installation), text(data, "nickname"),
          sex(data, "sex"), int32(data, "age")};
}
auto decode_get_friend_list(const Json &data, const GetFriendListParameters &p,
                            const ValueLimits &limits) -> FriendList {
  QueryBudget budget{limits};
  preflight_request(p, budget);
  budget.inspect(data);
  installation(p.installation);
  array(data);
  budget.node(0);
  budget.scope(p.installation, 1);
  budget.node(1);
  for (const auto &entry : data) {
    budget.node(2);
    project_user(entry, p.installation, budget, 3);
    project_text(entry, "nickname", budget, 3);
    project_text(entry, "remark", budget, 3);
  }
  FriendList result{p.installation, {}};
  result.entries.reserve(data.size());
  for (const auto &entry : data)
    result.entries.push_back({user(entry, p.installation),
                              text(entry, "nickname"), text(entry, "remark")});
  return result;
}
auto decode_get_group_info(const Json &data, const GetGroupInfoParameters &p,
                           const ValueLimits &limits) -> GroupInfo {
  QueryBudget budget{limits};
  preflight_request(p, budget);
  budget.inspect(data);
  const auto expected = native_id(p.group);
  if (integer(data, "group_id") != expected)
    malformed();
  project_group_info(data, p.group.installation, budget, 0);
  return group_info(data, p.group.installation);
}
auto decode_get_group_honor_info(const Json &data,
                                 const GetGroupHonorInfoParameters &p,
                                 const ValueLimits &limits) -> GroupHonorInfo {
  QueryBudget budget{limits};
  preflight_request(p, budget);
  budget.inspect(data);
  (void)honor_kind(p.type);
  const auto expected = native_id(p.group);
  if (integer(data, "group_id") != expected)
    malformed();
  budget.node(0);
  project_group(data, p.group.installation, budget, 1);
  budget.node(1); // requested_type
  if (data.contains("current_talkative"))
    project_honor_entry(field(data, "current_talkative"), p.group.installation,
                        budget, 1, true);
  for (const auto key : {"talkative_list", "performer_list", "legend_list",
                         "strong_newbie_list", "emotion_list"}) {
    if (!data.contains(key))
      continue;
    const auto &values = field(data, key);
    array(values);
    budget.node(1);
    for (const auto &entry : values)
      project_honor_entry(entry, p.group.installation, budget, 2, false);
  }
  // All categories, refs and restricted copies are reserved before
  // construction.
  GroupHonorInfo result{group(data, p.group.installation),
                        p.type,
                        std::nullopt,
                        std::nullopt,
                        std::nullopt,
                        std::nullopt,
                        std::nullopt,
                        std::nullopt};
  if (data.contains("current_talkative")) {
    const auto &value = field(data, "current_talkative");
    result.current_talkative.emplace(CurrentTalkative{
        user(value, p.group.installation), text(value, "nickname"),
        SensitiveValueFactory::text(text(value, "avatar")),
        int32(value, "day_count")});
  }
  result.talkative_list =
      honor_list(data, "talkative_list", p.group.installation);
  result.performer_list =
      honor_list(data, "performer_list", p.group.installation);
  result.legend_list = honor_list(data, "legend_list", p.group.installation);
  result.strong_newbie_list =
      honor_list(data, "strong_newbie_list", p.group.installation);
  result.emotion_list = honor_list(data, "emotion_list", p.group.installation);
  return result;
}
auto decode_get_group_list(const Json &data, const GetGroupListParameters &p,
                           const ValueLimits &limits) -> GroupList {
  QueryBudget budget{limits};
  preflight_request(p, budget);
  budget.inspect(data);
  installation(p.installation);
  array(data);
  budget.node(0);
  budget.scope(p.installation, 1);
  budget.node(1);
  for (const auto &entry : data)
    project_group_info(entry, p.installation, budget, 2);
  GroupList result{p.installation, {}};
  result.entries.reserve(data.size());
  for (const auto &entry : data)
    result.entries.push_back(group_info(entry, p.installation));
  return result;
}
auto decode_get_group_member_info(const Json &data,
                                  const GetGroupMemberInfoParameters &p,
                                  const ValueLimits &limits)
    -> GroupMemberInfo {
  QueryBudget budget{limits};
  preflight_request(p, budget);
  budget.inspect(data);
  member_scope(p.group, p.user);
  const auto expected_group = native_id(p.group);
  const auto expected_user = native_id(p.user);
  if (integer(data, "group_id") != expected_group ||
      integer(data, "user_id") != expected_user)
    malformed();
  budget.node(0);
  project_group(data, p.group.installation, budget, 1);
  project_user(data, p.group.installation, budget, 1);
  project_member_fields(data, budget, 1, false);
  return {group(data, p.group.installation), user(data, p.group.installation),
          member_fields(data)};
}
auto decode_get_group_member_list(const Json &data,
                                  const GetGroupMemberListParameters &p,
                                  const ValueLimits &limits)
    -> GroupMemberList {
  QueryBudget budget{limits};
  preflight_request(p, budget);
  budget.inspect(data);
  const auto expected = native_id(p.group);
  array(data);
  budget.node(0);
  budget.reference(p.group, 1);
  budget.node(1);
  for (const auto &entry : data) {
    if (integer(entry, "group_id") != expected)
      malformed();
    budget.node(2);
    project_group(entry, p.group.installation, budget, 3);
    project_user(entry, p.group.installation, budget, 3);
    project_member_fields(entry, budget, 3, true);
  }
  GroupMemberList result{p.group, {}};
  result.entries.reserve(data.size());
  for (const auto &entry : data)
    result.entries.push_back({group(entry, p.group.installation),
                              user(entry, p.group.installation),
                              listed_member_fields(entry)});
  return result;
}
} // namespace detail
} // namespace obcx::onebot11::bot::standard
