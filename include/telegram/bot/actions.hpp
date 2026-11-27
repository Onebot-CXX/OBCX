#pragma once

#include "core/bot/ids.hpp"

namespace obcx::telegram::bot {

inline const auto &surface =
    obcx::bot::surface_for_platform(obcx::bot::Platform::Telegram);

} // namespace obcx::telegram::bot
