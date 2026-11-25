#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>

namespace obcx::common {

/// Short human-readable duration, such as "45s", "12m 3s" or "2h 5m".
[[nodiscard]] inline auto describe_duration(
    const std::chrono::steady_clock::duration duration) -> std::string {
  const auto total = std::max<std::int64_t>(
      0, std::chrono::duration_cast<std::chrono::seconds>(duration).count());
  if (total < 60)
    return std::format("{}s", total);
  if (total < 3600)
    return std::format("{}m {}s", total / 60, total % 60);
  return std::format("{}h {}m", total / 3600, total % 3600 / 60);
}

/// Tracks one repeating failure so callers log its start, each change of
/// reason and its recovery once, instead of every attempt. Not thread-safe.
class FailureStreak {
public:
  /// Returns true for the first failure and whenever the reason changes.
  auto fail(const std::string_view reason) -> bool {
    if (since_ && reason_ == reason)
      return false;
    if (!since_)
      since_ = std::chrono::steady_clock::now();
    reason_ = reason;
    return true;
  }

  /// Returns how long the streak lasted if one just ended.
  auto recover() -> std::optional<std::chrono::steady_clock::duration> {
    if (!since_)
      return std::nullopt;
    const auto lasted = std::chrono::steady_clock::now() - *since_;
    since_.reset();
    reason_.clear();
    return lasted;
  }

private:
  std::optional<std::chrono::steady_clock::time_point> since_;
  std::string reason_;
};

} // namespace obcx::common
