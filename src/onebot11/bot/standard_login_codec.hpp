#pragma once

#include "onebot11/bot/standard_login.hpp"

namespace obcx::onebot11::bot::standard::detail {
auto encode_get_login_info(const GetLoginInfoParameters &, const ValueLimits &)
    -> obcx::bot::Json;
auto decode_get_login_info(const obcx::bot::Json &,
                           const GetLoginInfoParameters &, const ValueLimits &)
    -> LoginInfo;
} // namespace obcx::onebot11::bot::standard::detail
