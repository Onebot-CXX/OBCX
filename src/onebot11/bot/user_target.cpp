#include "onebot11/bot/user_target.hpp"
#include "native_refs.hpp"

namespace obcx::onebot11::bot {
auto user_target_matches(const UserTarget &target, const UserRef &user)
    -> bool {
  validate_user_target(target);
  detail::validate_onebot(user);
  return std::visit(
      [&](const auto &value) {
        using V = std::decay_t<decltype(value)>;
        if constexpr (std::same_as<V, UserRef>)
          return value == user;
        else
          return value.installation == user.installation &&
                 value.user_id == std::get<obcx::bot::OneBotUserId>(user.id).id;
      },
      target);
}
} // namespace obcx::onebot11::bot
