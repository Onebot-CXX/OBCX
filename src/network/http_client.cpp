#include "network/http_client.hpp"

#include "common/failure_streak.hpp"
#include "common/logger.hpp"
#include "network/curl_asio_multi.hpp"
#include "network/http_client_impl.hpp"

#include <boost/system/system_error.hpp>
#include <cctype>
#include <limits>
#include <map>
#include <mutex>
#include <string>
#include <utility>

namespace obcx::network {
namespace {

constexpr std::uint64_t kMaximumResponseHeaderBytes = 64ULL * 1024ULL;

[[nodiscard]] auto equal_header_name(std::string_view left,
                                     std::string_view right) -> bool {
  if (left.size() != right.size()) {
    return false;
  }
  for (std::size_t index = 0; index < left.size(); ++index) {
    if (std::tolower(static_cast<unsigned char>(left[index])) !=
        std::tolower(static_cast<unsigned char>(right[index]))) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] auto has_header(const std::map<std::string, std::string> &headers,
                              std::string_view name) -> bool {
  return std::ranges::any_of(headers, [name](const auto &entry) {
    return equal_header_name(entry.first, name);
  });
}

[[nodiscard]] auto build_headers(
    const common::ConnectionConfig &config, std::string_view body,
    const std::map<std::string, std::string> &supplied)
    -> std::map<std::string, std::string> {
  std::map<std::string, std::string> headers;
  const auto set_default = [&headers, &supplied](std::string name,
                                                 std::string value) {
    if (!has_header(supplied, name)) {
      headers.emplace(std::move(name), std::move(value));
    }
  };
  set_default("User-Agent",
              "Mozilla/5.0 (X11; Linux x86_64; rv:142.0) Gecko/20100101 "
              "Firefox/142.0");
  set_default("Accept",
              "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q="
              "0.8");
  set_default("Accept-Language", "en-US,en;q=0.5");
  set_default("DNT", "1");
  set_default("Sec-GPC", "1");
  set_default("Connection", "keep-alive");
  set_default("Upgrade-Insecure-Requests", "1");
  set_default("Sec-Fetch-Dest", "document");
  set_default("Sec-Fetch-Mode", "navigate");
  set_default("Sec-Fetch-Site", "cross-site");
  set_default("Priority", "u=0, i");
  set_default("Pragma", "no-cache");
  set_default("Cache-Control", "no-cache");
  if (!body.empty()) {
    set_default("Content-Type", "application/json");
  }
  if (!config.access_token.empty() && !has_header(supplied, "Authorization")) {
    headers.emplace("Authorization", "Bot " + config.access_token);
  }
  for (const auto &[name, value] : supplied) {
    headers.insert_or_assign(name, value);
  }
  return headers;
}

[[nodiscard]] auto request_url(const common::ConnectionConfig &config,
                               std::string_view path, bool explicit_transport)
    -> std::string {
  std::string host = config.host;
  if (host.find(':') != std::string::npos &&
      !(host.starts_with('[') && host.ends_with(']'))) {
    host = '[' + host + ']';
  }
  const auto scheme =
      config.use_ssl || (!explicit_transport && config.port == 443) ? "https"
                                                                    : "http";
  std::string normalized_path;
  if (path.empty()) {
    normalized_path = "/";
  } else if (path.front() == '/') {
    normalized_path = path;
  } else {
    normalized_path.reserve(path.size() + 1);
    normalized_path.push_back('/');
    normalized_path.append(path);
  }
  return std::string{scheme} + "://" + host + ':' +
         std::to_string(config.port) + normalized_path;
}

[[nodiscard]] auto curl_request(
    const HttpClientState::Settings &settings,
    const detail::CurlHttpMethod method, std::string_view path,
    std::string_view body, const std::map<std::string, std::string> &headers,
    const std::uint64_t response_body_limit) -> detail::CurlRequest {
  const auto &config = settings.config;
  return {
      .method = method,
      .url = request_url(config, path, settings.explicit_transport),
      .headers = build_headers(config, body, headers),
      .body = std::string{body},
      .connect_timeout = config.connect_timeout,
      .total_timeout = settings.explicit_transport ? config.action_timeout
                                                   : config.connect_timeout,
      .maximum_response_bytes = response_body_limit,
      .maximum_header_bytes = kMaximumResponseHeaderBytes,
      .ca_bundle = std::nullopt,
      .proxy = settings.proxy,
  };
}

auto request_until_owned(std::shared_ptr<HttpClientState> self,
                         detail::CurlHttpMethod method, std::string path,
                         std::string body,
                         std::map<std::string, std::string> headers,
                         std::uint64_t maximum_response_bytes,
                         detail::HttpDeadline deadline,
                         detail::HttpWriteEligibility eligible)
    -> asio::awaitable<detail::HttpCallResult> {
  const auto cancellation = co_await asio::this_coro::cancellation_state;
  if (cancellation.cancelled() != asio::cancellation_type::none) {
    co_return detail::HttpCallResult{
        asio::error::operation_aborted, false, 0, {}};
  }
  if (!eligible || maximum_response_bytes == 0 ||
      maximum_response_bytes > std::string{}.max_size() ||
      maximum_response_bytes > std::numeric_limits<std::int64_t>::max()) {
    co_return detail::HttpCallResult{
        asio::error::invalid_argument, false, 0, {}};
  }
  if (std::chrono::steady_clock::now() >= deadline) {
    co_return detail::HttpCallResult{asio::error::timed_out, false, 0, {}};
  }
  try {
    const auto settings = self->settings();
    auto driver = self->driver();
    detail::CurlRequest request{
        .method = method,
        .url = request_url(settings.config, path, settings.explicit_transport),
        .headers = build_headers(settings.config, body, headers),
        .body = std::move(body),
        .connect_timeout = settings.config.connect_timeout,
        .total_timeout = settings.config.connect_timeout,
        .maximum_response_bytes = maximum_response_bytes,
        .maximum_header_bytes = kMaximumResponseHeaderBytes,
        .ca_bundle = std::nullopt,
        .proxy = settings.proxy,
    };
    co_return co_await driver->perform_until(std::move(request), deadline,
                                             std::move(eligible));
  } catch (const boost::system::system_error &error) {
    co_return detail::HttpCallResult{error.code(), false, 0, {}};
  } catch (const HttpClientError &) {
    // settings()/driver() reject a closed client before any transfer exists.
    co_return detail::HttpCallResult{
        asio::error::operation_aborted, false, 0, {}};
  } catch (...) {
    co_return detail::HttpCallResult{
        asio::error::invalid_argument, false, 0, {}};
  }
}

[[nodiscard]] auto strip_line_end(std::string line) -> std::string {
  while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) {
    line.pop_back();
  }
  return line;
}

[[nodiscard]] auto make_response(detail::CurlResponse value) -> HttpResponse {
  HttpResponse response;
  if (value.status_code > std::numeric_limits<unsigned int>::max()) {
    throw HttpClientError("HTTP response status is out of range");
  }
  response.status_code = static_cast<unsigned int>(value.status_code);
  response.body = std::move(value.body);
  response.raw_response.version(11);
  response.raw_response.result(response.status_code);
  response.raw_response.body() = response.body;
  for (auto &header_line : value.header_lines) {
    auto line = strip_line_end(std::move(header_line));
    if (line.empty() || line.starts_with("HTTP/")) {
      continue;
    }
    const auto separator = line.find(':');
    if (separator == std::string::npos) {
      continue;
    }
    auto name = line.substr(0, separator);
    auto value_start = separator + 1;
    while (value_start < line.size() &&
           std::isspace(static_cast<unsigned char>(line[value_start]))) {
      ++value_start;
    }
    if (equal_header_name(name, "Content-Encoding") ||
        equal_header_name(name, "Content-Length")) {
      continue;
    }
    try {
      response.raw_response.set(name, line.substr(value_start));
    } catch (const std::exception &) {
      // libcurl accepted the wire header; omit values Beast cannot represent.
    }
  }
  response.raw_response.prepare_payload();
  return response;
}

[[noreturn]] void throw_request_error(
    std::string_view method, const boost::system::error_code &error,
    const HttpRequestSubmissionState submission_state) {
  std::string message{"HTTP "};
  message.append(method);
  if (error == asio::error::timed_out) {
    message.append(" request timed out");
  } else if (error == asio::error::operation_aborted) {
    message.append(" request cancelled");
  } else if (error == asio::error::message_size) {
    message.append(" response body limit exceeded");
  } else {
    message.append(" request failed: ");
    message.append(error.message());
  }
  const auto kind =
      error == asio::error::timed_out           ? HttpClientErrorKind::Timeout
      : error == asio::error::operation_aborted ? HttpClientErrorKind::Cancelled
      : detail::curl_error_transient_transport(error)
          ? HttpClientErrorKind::TransientTransportFailure
          : HttpClientErrorKind::TransportFailure;
  throw HttpClientError(message, submission_state, kind);
}

// Process-wide, because callers may create a new client for every request.
class EndpointHealth {
public:
  static auto instance() -> EndpointHealth & {
    static EndpointHealth health;
    return health;
  }

  void failed(const std::string &endpoint, std::string_view method,
              const std::string &reason) {
    bool first = false;
    {
      std::lock_guard lock(mutex_);
      first = streaks_[endpoint].fail(reason);
    }
    if (first)
      OBCX_WARN("HTTP {} to {} failed: {}", method, endpoint, reason);
    else
      OBCX_DEBUG("HTTP {} to {} failed again: {}", method, endpoint, reason);
  }

  void succeeded(const std::string &endpoint) {
    std::optional<std::chrono::steady_clock::duration> lasted;
    {
      std::lock_guard lock(mutex_);
      const auto it = streaks_.find(endpoint);
      if (it == streaks_.end())
        return;
      lasted = it->second.recover();
      streaks_.erase(it);
    }
    if (lasted)
      OBCX_INFO("HTTP to {} recovered after {}", endpoint,
                common::describe_duration(*lasted));
  }

private:
  std::mutex mutex_;
  std::map<std::string, common::FailureStreak> streaks_;
};

} // namespace

HttpClient::HttpClient(asio::io_context &ioc,
                       const common::ConnectionConfig &config)
    : HttpClient(ioc.get_executor(), config) {}

HttpClient::HttpClient(asio::any_io_executor executor,
                       const common::ConnectionConfig &config)
    : pimpl_(std::make_unique<Impl>(std::move(executor), config)) {}

HttpClient::~HttpClient() { pimpl_->state->close(); }

auto detail::HttpCallAccess::make_explicit_client(
    asio::any_io_executor executor, const common::ConnectionConfig &config)
    -> std::unique_ptr<HttpClient> {
  auto client = std::make_unique<HttpClient>(std::move(executor), config);
  client->pimpl_->state->explicit_transport = true;
  return client;
}

auto detail::HttpCallAccess::get_until(
    HttpClient &client, std::string path,
    std::map<std::string, std::string> headers,
    std::uint64_t maximum_response_bytes, HttpDeadline deadline,
    HttpWriteEligibility eligible) -> asio::awaitable<HttpCallResult> {
  return request_until_owned(client.pimpl_->state, CurlHttpMethod::Get,
                             std::move(path), {}, std::move(headers),
                             maximum_response_bytes, deadline,
                             std::move(eligible));
}

auto detail::HttpCallAccess::post_until(
    HttpClient &client, std::string path, std::string body,
    std::map<std::string, std::string> headers,
    std::uint64_t maximum_response_bytes, HttpDeadline deadline,
    HttpWriteEligibility eligible) -> asio::awaitable<HttpCallResult> {
  return request_until_owned(client.pimpl_->state, CurlHttpMethod::Post,
                             std::move(path), std::move(body),
                             std::move(headers), maximum_response_bytes,
                             deadline, std::move(eligible));
}

auto HttpClient::post(std::string_view path, std::string_view body,
                      const std::map<std::string, std::string> &headers,
                      const std::optional<std::uint64_t> response_body_limit)
    -> asio::awaitable<HttpResponse> {
  return HttpClientState::perform(pimpl_->state, detail::CurlHttpMethod::Post,
                                  std::string{path}, std::string{body}, headers,
                                  response_body_limit);
}

auto HttpClient::get(std::string_view path,
                     const std::map<std::string, std::string> &headers,
                     const std::optional<std::uint64_t> response_body_limit)
    -> asio::awaitable<HttpResponse> {
  return HttpClientState::perform(pimpl_->state, detail::CurlHttpMethod::Get,
                                  std::string{path}, {}, headers,
                                  response_body_limit);
}

auto HttpClient::head(std::string_view path,
                      const std::map<std::string, std::string> &headers)
    -> asio::awaitable<HttpResponse> {
  return HttpClientState::perform(pimpl_->state, detail::CurlHttpMethod::Head,
                                  std::string{path}, {}, headers, std::nullopt);
}

auto HttpClientState::perform(
    std::shared_ptr<HttpClientState> self, const detail::CurlHttpMethod method,
    std::string path, std::string body,
    std::map<std::string, std::string> headers,
    const std::optional<std::uint64_t> response_body_limit)
    -> asio::awaitable<HttpResponse> {
  const auto settings = self->settings();
  const auto selected_limit =
      response_body_limit.value_or(settings.response_body_limit);
  if (selected_limit == 0) {
    throw std::invalid_argument("HTTP response body limit must be positive");
  }
  auto driver = self->driver();
  auto value =
      curl_request(settings, method, path, body, headers, selected_limit);
  const std::string_view method_name =
      method == detail::CurlHttpMethod::Post  ? "POST"
      : method == detail::CurlHttpMethod::Get ? "GET"
                                              : "HEAD";
  // The path is never logged because Telegram paths carry the bot token.
  const auto endpoint =
      settings.config.port == 443 || settings.config.port == 80
          ? settings.config.host
          : settings.config.host + ":" + std::to_string(settings.config.port);
  try {
    auto response = co_await driver->perform(std::move(value));
    self->mark_connected();
    EndpointHealth::instance().succeeded(endpoint);
    co_return make_response(std::move(response));
  } catch (const boost::system::system_error &error) {
    self->connected = false;
    if (error.code() == asio::error::operation_aborted)
      OBCX_DEBUG("HTTP {} to {} cancelled", method_name, endpoint);
    else
      EndpointHealth::instance().failed(endpoint, method_name,
                                        error.code().message());
    const auto submission_state =
        method == detail::CurlHttpMethod::Post &&
                detail::curl_error_definitely_not_submitted(error.code())
            ? HttpRequestSubmissionState::DefinitelyNotSubmitted
            : HttpRequestSubmissionState::PossiblySubmitted;
    throw_request_error(method_name, error.code(), submission_state);
  } catch (const HttpClientError &) {
    self->connected = false;
    throw;
  } catch (const std::exception &) {
    self->connected = false;
    throw HttpClientError("HTTP " + std::string{method_name} +
                              " request could not be prepared",
                          HttpRequestSubmissionState::DefinitelyNotSubmitted);
  }
}

void HttpClient::set_timeout(const std::chrono::milliseconds timeout) {
  if (timeout.count() <= 0) {
    throw std::invalid_argument("HTTP timeout must be positive");
  }
  std::lock_guard lock(pimpl_->state->mutex);
  pimpl_->state->config.connect_timeout = timeout;
}

void HttpClient::set_response_body_limit(const std::uint64_t bytes) {
  if (bytes == 0) {
    throw std::invalid_argument("HTTP response body limit must be positive");
  }
  std::lock_guard lock(pimpl_->state->mutex);
  pimpl_->state->response_body_limit = bytes;
}

auto HttpClient::response_body_limit() const -> std::uint64_t {
  std::lock_guard lock(pimpl_->state->mutex);
  return pimpl_->state->response_body_limit;
}

auto HttpClient::is_connected() const -> bool {
  return pimpl_->state->connected.load();
}

auto HttpClient::get_timeout() const -> std::chrono::milliseconds {
  std::lock_guard lock(pimpl_->state->mutex);
  return pimpl_->state->config.connect_timeout;
}

auto HttpClient::get_host() const -> const std::string & {
  return pimpl_->state->config.host;
}

auto HttpClient::get_port() const -> std::uint16_t {
  return pimpl_->state->config.port;
}

auto HttpClient::use_ssl() const -> bool {
  return pimpl_->state->config.port == 443 || pimpl_->state->config.use_ssl;
}

auto HttpClient::get_ssl_context() const -> ssl::context * { return nullptr; }

void HttpClient::close() {
  pimpl_->state->close();
  OBCX_INFO("HTTP client closed");
}

} // namespace obcx::network
