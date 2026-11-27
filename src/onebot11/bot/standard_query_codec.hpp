#pragma once

// Process-private pure codecs. Inputs are completed native data, not envelopes.
// The execution layer must enforce ingress bytes, disposition and origin first;
// its enclosing parameter/result envelope must retain aggregate budgeting.
#include "onebot11/bot/standard_queries.hpp"

namespace obcx::onebot11::bot::standard::detail {

using QueryJson = obcx::bot::Json;

auto encode_get_msg(const GetMessageParameters &,
                    const obcx::bot::BotInstallationRef &expected_installation,
                    const ValueLimits &) -> QueryJson;
auto encode_get_forward_msg(
    const GetForwardMessageParameters &,
    const obcx::bot::BotInstallationRef &expected_installation,
    const ValueLimits &) -> QueryJson;
auto encode_get_stranger_info(const GetStrangerInfoParameters &,
                              const ValueLimits &) -> QueryJson;
auto encode_get_friend_list(const GetFriendListParameters &,
                            const ValueLimits &) -> QueryJson;
auto encode_get_group_info(const GetGroupInfoParameters &, const ValueLimits &)
    -> QueryJson;
auto encode_get_group_honor_info(const GetGroupHonorInfoParameters &,
                                 const ValueLimits &) -> QueryJson;
auto encode_get_group_list(const GetGroupListParameters &, const ValueLimits &)
    -> QueryJson;
auto encode_get_group_member_info(const GetGroupMemberInfoParameters &,
                                  const ValueLimits &) -> QueryJson;
auto encode_get_group_member_list(const GetGroupMemberListParameters &,
                                  const ValueLimits &) -> QueryJson;

auto decode_get_stranger_info(const QueryJson &,
                              const GetStrangerInfoParameters &,
                              const ValueLimits &) -> StrangerInfo;
auto decode_get_friend_list(const QueryJson &, const GetFriendListParameters &,
                            const ValueLimits &) -> FriendList;
auto decode_get_group_info(const QueryJson &, const GetGroupInfoParameters &,
                           const ValueLimits &) -> GroupInfo;
auto decode_get_group_honor_info(const QueryJson &,
                                 const GetGroupHonorInfoParameters &,
                                 const ValueLimits &) -> GroupHonorInfo;
auto decode_get_group_list(const QueryJson &, const GetGroupListParameters &,
                           const ValueLimits &) -> GroupList;
auto decode_get_group_member_info(const QueryJson &,
                                  const GetGroupMemberInfoParameters &,
                                  const ValueLimits &) -> GroupMemberInfo;
auto decode_get_group_member_list(const QueryJson &,
                                  const GetGroupMemberListParameters &,
                                  const ValueLimits &) -> GroupMemberList;

} // namespace obcx::onebot11::bot::standard::detail
