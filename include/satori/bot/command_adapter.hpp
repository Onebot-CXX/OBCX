#pragma once

#include "core/command/command_platform_adapter.hpp"
#include <memory>

namespace obcx::satori::bot {
auto make_command_adapter() -> std::shared_ptr<core::ICommandPlatformAdapter>;
}
