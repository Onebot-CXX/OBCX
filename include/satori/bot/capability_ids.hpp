#pragma once

#include "core/bot/component_descriptor.hpp"
#include <vector>

namespace obcx::satori::bot::capability_ids {
inline constexpr char protocol[] = "satori.protocol";
inline constexpr char transport[] = "satori.transport";
inline constexpr char event_ingress_component[] = "satori.event-ingress";
inline constexpr char operations_component[] = "satori.operations";

inline auto protocol_and_transport() -> std::vector<core::CapabilityId> {
  return {core::CapabilityId{protocol}, core::CapabilityId{transport}};
}
} // namespace obcx::satori::bot::capability_ids
