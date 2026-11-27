#include "satori/network/connection_manager.hpp"

#include "../bot/received_media.hpp"
#include "common/logger.hpp"
#include "network/http_call.hpp"
#include "network/websocket_client.hpp"

#include <boost/asio/co_spawn.hpp>
#include <boost/asio/redirect_error.hpp>

#include <algorithm>
#include <limits>
#include <mutex>

namespace obcx::satori::network {
namespace asio = boost::asio;
namespace net = obcx::network;
namespace bot = obcx::bot;
namespace {
using Code = bot::BotOperationErrorCode;
using Clock = std::chrono::steady_clock;
constexpr auto initial_backoff = std::chrono::milliseconds(250);
constexpr auto maximum_backoff = std::chrono::milliseconds(30000);

auto now() -> bot::TimePoint {
  return {std::chrono::duration_cast<std::chrono::milliseconds>(
              std::chrono::system_clock::now().time_since_epoch())
              .count()};
}
auto connection_config(const configuration::Connection &cfg)
    -> common::ConnectionConfig {
  common::ConnectionConfig result;
  result.host = cfg.host;
  result.port = cfg.port;
  result.use_ssl = cfg.use_tls;
  result.connect_timeout = cfg.connect_timeout;
  result.action_timeout = cfg.action_timeout;
  // All credentials are attached only at the RPC boundary, never on GET.
  return result;
}
auto escape_path_parameter(std::string_view raw) -> std::string {
  std::string encoded;
  const auto *hex = "0123456789ABCDEF";
  for (unsigned char c : raw) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') {
      encoded += static_cast<char>(c);
    } else {
      encoded += '%';
      encoded += hex[c >> 4];
      encoded += hex[c & 15];
    }
  }
  return encoded;
}
auto escape_query(std::string_view raw) -> std::string {
  std::string encoded;
  const auto *hex = "0123456789ABCDEF";
  for (unsigned char c : raw) {
    if (c >= 0x21 && c <= 0x7e) {
      encoded += static_cast<char>(c);
    } else {
      encoded += '%';
      encoded += hex[c >> 4];
      encoded += hex[c & 15];
    }
  }
  return encoded;
}
auto media_path(std::string_view url, const configuration::Connection &cfg)
    -> std::optional<std::string> {
  if (!adapter::valid_asset_url(url))
    return std::nullopt;
  if (url.starts_with("internal:")) {
    // Koishi internal routes begin with the owning platform and account.
    url.remove_prefix(std::string_view("internal:").size());
    const auto query_pos = url.find('?');
    const auto path = url.substr(0, query_pos);
    const auto query =
        query_pos == url.npos ? std::string_view{} : url.substr(query_pos);
    if (path.empty() || path.back() == '/' || path.find('%') != path.npos ||
        cfg.satori_platform.find('/') != cfg.satori_platform.npos ||
        cfg.self_id.find('/') != cfg.self_id.npos ||
        !path.starts_with(cfg.satori_platform + "/" + cfg.self_id + "/"))
      return std::nullopt;
    std::string encoded_path;
    for (std::size_t start = 0; start < path.size();) {
      const auto end = path.find('/', start);
      const auto part = path.substr(start, end - start);
      if (part.empty() || part == "." || part == "..")
        return std::nullopt;
      if (!encoded_path.empty())
        encoded_path += '/';
      encoded_path += escape_path_parameter(part);
      if (end == path.npos)
        break;
      start = end + 1;
    }
    if (!query.empty())
      encoded_path += escape_query(query);
    return cfg.base_path + "/v1/internal/" + encoded_path;
  }
  if (!url.starts_with("http://") && !url.starts_with("https://") &&
      !url.starts_with("satori:"))
    return std::nullopt;
  // Delegate third-party and satori: reachability to the configured Koishi
  // server's proxy allowlist. No URI from a message controls OBCX's DNS target
  // or headers.
  return cfg.base_path + "/v1/proxy/" + escape_path_parameter(url);
}
} // namespace

struct SatoriConnectionManager::State : std::enable_shared_from_this<State> {
  struct Session {
    Session(asio::io_context &ioc, asio::any_io_executor executor)
        : ws(std::make_shared<net::WebsocketClient>(ioc)),
          timer(std::move(executor)) {}
    std::shared_ptr<net::WebsocketClient> ws;
    asio::steady_timer timer;
    bool retired{};
    bool identified{};
    bool awaiting_pong{};
    bool healthy{};
    std::optional<std::uint64_t> committed_sequence;
  };
  State(asio::io_context &ioc, configuration::Connection cfg,
        bot::BotInstallationRef installation,
        std::shared_ptr<core::BoundedFileReader> reader)
      : ioc(ioc), strand(asio::make_strand(ioc)), reconnect(strand),
        config(std::move(cfg)), installation(std::move(installation)),
        self_user{this->installation, bot::SatoriUserId{config.self_id}},
        reader(std::move(reader)),
        http(net::detail::HttpCallAccess::make_explicit_client(
            strand, connection_config(config))),
        cache(std::make_shared<core::SelfIdentityCache>(
            ioc.get_executor(), this->installation,
            config.self_identity_refresh_interval)),
        receipts(this->installation) {
    self_user.validate();
    if (this->installation.platform != bot::Platform::Satori)
      throw std::invalid_argument("Satori installation required");
  }

  void install_loader() {
    cache->configure(
        [weak = weak_from_this()](core::SelfIdentityOrigin origin) {
          return load_self(weak.lock(), std::move(origin));
        });
  }
  auto headers(std::string content_type) const
      -> std::map<std::string, std::string> {
    return {{"Authorization", "Bearer " + config.access_token},
            {"Satori-Platform", config.satori_platform},
            {"Satori-User-ID", config.self_id},
            {"Content-Type", std::move(content_type)}};
  }
  auto path(std::string_view method) const -> std::string {
    return config.base_path + "/v1/" + std::string(method);
  }

  void start(EventCallback callback) {
    std::lock_guard lock(mutex);
    if (!callback || started || stopped)
      throw std::logic_error("Satori connection cannot start");
    event_callback = std::make_shared<const EventCallback>(std::move(callback));
    started = true;
    try {
      asio::co_spawn(strand, run(shared_from_this()),
                     [self = shared_from_this()](std::exception_ptr error) {
                       if (error) {
                         self->stop();
                         OBCX_WARN(
                             "Satori event connection stopped unexpectedly");
                       }
                     });
    } catch (...) {
      stop();
      throw;
    }
  }

  void stop() noexcept {
    std::lock_guard lock(mutex);
    if (std::exchange(stopped, true))
      return;
    session_ready = false;
    cache->close();
    receipts.clear();
    event_callback = {};
    try {
      http->close();
    } catch (...) {
    }
    if (!started)
      return;
    try {
      asio::post(strand, [self = shared_from_this()] {
        self->reconnect.cancel();
        if (const auto s = self->session)
          self->fail(s);
      });
    } catch (...) {
      // Admission is already closed. The existing timers bound pending work.
    }
  }

  auto available() const -> bool {
    std::lock_guard lock(mutex);
    return started && !stopped;
  }
  auto ready() const -> bool {
    std::lock_guard lock(mutex);
    return session_ready && !stopped;
  }
  void retire() {
    receipts.clear();
    if (std::exchange(session_ready, false)) {
      try {
        cache->connection_changed(false);
      } catch (...) {
        // The synchronous cache fence precedes its timer cleanup post.
      }
    }
  }
  void fail(const std::shared_ptr<Session> &s) {
    std::lock_guard lock(mutex);
    if (session != s || std::exchange(s->retired, true))
      return;
    retire();
    s->timer.cancel();
    s->ws->abort();
  }
  void send(const std::shared_ptr<Session> &s, std::string wire) {
    const auto eligible = [self = shared_from_this(), s] {
      std::lock_guard lock(self->mutex);
      return !self->stopped && self->session == s && !s->retired;
    };
    asio::co_spawn(strand, s->ws->send(std::move(wire), eligible),
                   [self = shared_from_this(), s](std::exception_ptr error) {
                     if (error)
                       self->fail(s);
                   });
  }
  void watchdog(const std::shared_ptr<Session> &s,
                std::chrono::milliseconds interval) {
    s->timer.expires_after(interval);
    s->timer.async_wait(
        [self = shared_from_this(), s](const boost::system::error_code &error) {
          if (error || self->session != s || s->retired)
            return;
          try {
            std::lock_guard lock(self->mutex);
            if (self->stopped || !self->session_ready || s->awaiting_pong) {
              self->fail(s);
              return;
            }
            s->awaiting_pong = true;
            self->send(s, adapter::ping());
            self->watchdog(s, self->config.heartbeat_interval);
          } catch (...) {
            self->fail(s);
          }
        });
  }
  void connected(const std::shared_ptr<Session> &s,
                 const boost::system::error_code &error) {
    std::lock_guard lock(mutex);
    if (error || stopped) {
      fail(s);
      return;
    }
    send(s, adapter::identify(config.access_token, sequence).dump());
    s->identified = true;
    watchdog(s, config.connect_timeout); // READY must not wait indefinitely.
  }

  auto read_handler(const std::shared_ptr<Session> &s)
      -> net::WebsocketClient::MessageHandler {
    const auto origin = cache->capture_origin();
    return [self = shared_from_this(), s,
            origin](const boost::system::error_code &error,
                    const std::string &wire) {
      if (error)
        return;
      self->receive(s, origin, wire);
    };
  }
  void receive(const std::shared_ptr<Session> &s,
               const std::optional<core::SelfIdentityOrigin> &origin,
               std::string_view wire) {
    std::lock_guard lock(mutex);
    if (stopped || session != s || s->retired)
      return;
    try {
      const auto signal = adapter::parse_signal(wire);
      if (signal.op == adapter::Opcode::Ready) {
        if (!s->identified || session_ready) {
          fail(s);
          return;
        }
        try {
          const auto self =
              adapter::ready_self(signal.body, installation,
                                  config.satori_platform, config.self_id);
          if (self) {
            session_ready =
                true; // Eligible for teardown even if the cache throws.
            cache->connection_changed(true);
            const auto established = cache->capture_origin();
            if (established &&
                cache->publish_self(*established, *self).accepted()) {
              watchdog(s, config.heartbeat_interval);
              return;
            }
          }
        } catch (const std::exception &) {
        }
        OBCX_DEBUG("Satori READY did not establish the configured login");
        fail(s);
      } else if (signal.op == adapter::Opcode::Pong) {
        if (session_ready && s->awaiting_pong) {
          s->awaiting_pong = false;
          s->healthy = true;
        }
      } else if (signal.op == adapter::Opcode::Event && session_ready &&
                 origin) {
        event(s, *origin, signal.body);
      }
    } catch (const std::exception &) {
      OBCX_DEBUG("Satori ignored an invalid event frame");
    }
  }
  void event(const std::shared_ptr<Session> &s,
             const core::SelfIdentityOrigin &origin,
             const adapter::Json &body) {
    if (!adapter::matches_event_login(body, config.satori_platform,
                                      config.self_id))
      return;
    if (!cache->matches_observed_user(origin, self_user))
      return;
    const auto next = adapter::event_sequence(body);
    // A running server resumes strictly after the supplied cursor. Enforce
    // order within one socket, but allow a restarted server's new sequence
    // to start lower after READY; Satori has no server epoch in READY.
    if (s->committed_sequence && next <= *s->committed_sequence)
      return;
    const auto type = body.find("type");
    if (type == body.end() || !type->is_string() ||
        type->get_ref<const std::string &>().empty())
      return;

    // Stage all media until the entire event is validated. Malformed, alien,
    // duplicate and unsupported events never register a locator.
    satori::bot::detail::ReceivedMediaStore::Pending pending;
    const auto registrar =
        [&](bot::SatoriMediaId::Kind kind,
            std::string_view url) -> std::optional<bot::MediaRef> {
      auto target = media_path(url, config);
      if (!target)
        return std::nullopt;
      return receipts.stage(pending, origin, kind, std::move(*target));
    };
    const auto decoded =
        adapter::decode_event(body, installation, config.satori_platform,
                              config.self_id, now(), registrar);
    if (!cache->matches_observed_user(origin, self_user))
      return;
    if (!decoded) {
      // A valid but unhandled event has no ingress effects.
      sequence = s->committed_sequence = next;
      return;
    }
    bool offline = false;
    if (const auto *updated = std::get_if<adapter::LoginUpdated>(&*decoded)) {
      offline = !updated->online;
      if (!offline && !cache->publish_self(origin, updated->self).accepted())
        return;
    }
    const auto first_new =
        pending.empty() ? std::nullopt : std::optional{pending.begin()->first};
    receipts.commit(pending);
    try {
      // A local copy permits stop() from inside the callback. Callback code
      // that queues later ingress must preserve the original authority token.
      const auto callback = event_callback;
      if (!(*callback)(*decoded, origin) && first_new)
        receipts.discard_from(*first_new);
    } catch (...) {
      if (first_new)
        receipts.discard_from(*first_new);
      if (offline)
        fail(s);
      OBCX_WARN("Satori event callback failed");
      return;
    }
    if (stopped || !cache->matches_observed_user(origin, self_user))
      return;
    receipts.trim();
    sequence = s->committed_sequence = next;
    if (offline)
      fail(s);
  }

  static auto run(std::shared_ptr<State> self) -> asio::awaitable<void> {
    auto backoff = initial_backoff;
    while (self->available()) {
      auto s = std::make_shared<Session>(self->ioc, self->strand);
      self->session = s;
      const net::WebsocketConnectOptions options{
          self->config.host,
          std::to_string(self->config.port),
          self->path("events"),
          self->config.use_tls,
          self->config.connect_timeout,
          std::nullopt,
          adapter::maximum_wire_bytes};
      co_await s->ws->run(
          options,
          [self, s](const boost::system::error_code &error,
                    const std::string &) { self->connected(s, error); },
          [self, s] { return self->read_handler(s); });
      self->fail(s);
      self->session.reset();
      if (!self->available())
        co_return;
      if (s->healthy)
        backoff = initial_backoff;
      self->reconnect.expires_after(backoff);
      backoff = std::min(backoff * 2, maximum_backoff);
      boost::system::error_code error;
      co_await self->reconnect.async_wait(
          asio::redirect_error(asio::use_awaitable, error));
      if (error)
        co_return;
    }
  }

  static auto rpc(std::shared_ptr<State> self, adapter::RpcRequest request)
      -> asio::awaitable<adapter::DecodedRpc> {
    using Result = adapter::DecodedRpc;
    if (!self->available())
      co_return bot::failed_operation<adapter::RpcValue>(
          Code::Cancelled, "Satori transport is closed");
    adapter::EncodedRpc encoded;
    try {
      encoded = adapter::encode_rpc(request, self->installation);
    } catch (const std::exception &) {
      co_return bot::failed_operation<adapter::RpcValue>(
          Code::InvalidRequest, "Invalid Satori request");
    }
    const bool mutating = std::visit(
        []<typename T>(const T &) {
          return std::same_as<T, adapter::CreateMessage> ||
                 std::same_as<T, adapter::DeleteMessage> ||
                 std::same_as<T, adapter::UpdateMessage> ||
                 std::same_as<T, adapter::CreateReaction> ||
                 std::same_as<T, adapter::DeleteReaction>;
        },
        request);
    const auto prevent_unsafe_retry = [mutating](Result result) {
      if (mutating && result.error &&
          result.error->submission_safety ==
              bot::SubmissionSafety::PossiblySubmitted)
        result.error->retryable = false;
      return result;
    };
    try {
      const auto path = self->path(encoded.method);
      const auto headers = self->headers("application/json");
      const auto response = co_await self->http->post(
          path, encoded.body, headers, adapter::maximum_wire_bytes);
      co_return prevent_unsafe_retry(adapter::decode_rpc(
          request, response, self->installation, self->config.satori_platform,
          self->config.self_id, now()));
    } catch (const net::HttpClientError &error) {
      co_return prevent_unsafe_retry(
          Result::failure(adapter::transport_error(error)));
    } catch (const std::exception &) {
      co_return bot::failed_operation<adapter::RpcValue>(
          Code::TransportFailure, "Satori request did not complete", false,
          bot::SubmissionSafety::PossiblySubmitted);
    }
  }

  static auto load_self(std::shared_ptr<State> self,
                        core::SelfIdentityOrigin origin)
      -> asio::awaitable<core::SelfIdentityCache::Result> {
    const auto current = [&] {
      return self && self->ready() &&
             self->cache->matches_observed_user(origin, self->self_user);
    };
    if (!current())
      co_return bot::failed_operation<bot::SelfInfo>(
          Code::CacheUnavailable, "Satori login is not ready");
    auto result = co_await rpc(self, adapter::GetLogin{});
    if (!current())
      co_return bot::failed_operation<bot::SelfInfo>(
          Code::CacheUnavailable, "Satori login is not ready");
    if (!result.ok())
      co_return core::SelfIdentityCache::Result::failure(
          std::move(*result.error));
    co_return core::SelfIdentityCache::Result::success(
        std::get<bot::SelfInfo>(std::move(*result.value)));
  }

  static auto upload(std::shared_ptr<State> self,
                     std::variant<bot::LocalFile, bot::BytesSource> source,
                     std::size_t maximum_bytes)
      -> asio::awaitable<UploadResult> {
    if (!self->available())
      co_return bot::failed_operation<UploadedAsset>(
          Code::Cancelled, "Satori transport is closed");
    adapter::MultipartUpload encoded;
    std::size_t byte_count{};
    try {
      if (!maximum_bytes || maximum_bytes > bot::detail::bot_maximum_bytes)
        throw std::invalid_argument("Invalid media byte limit");
      const auto &metadata = std::visit(
          [](const auto &value) -> const bot::MediaMetadata & {
            value.validate();
            return value.metadata;
          },
          source);
      if (metadata.size_bytes && *metadata.size_bytes > maximum_bytes)
        co_return bot::failed_operation<UploadedAsset>(
            Code::MediaTooLarge, "Satori attachment exceeds the byte limit");
      std::string bytes;
      if (const auto *file = std::get_if<bot::LocalFile>(&source)) {
        const core::FileReadRequest read{file->path, maximum_bytes,
                                         Clock::now() +
                                             self->config.action_timeout};
        if (!self->reader)
          co_return bot::failed_operation<UploadedAsset>(
              Code::UnsupportedAction,
              "Satori local file uploads are unavailable");
        bytes = co_await self->reader->read(read);
        if (metadata.size_bytes && *metadata.size_bytes != bytes.size())
          throw std::invalid_argument("Attachment size mismatch");
      } else {
        const auto &owned = std::get<bot::BytesSource>(source).bytes;
        if (owned.size() > maximum_bytes)
          co_return bot::failed_operation<UploadedAsset>(
              Code::MediaTooLarge, "Satori attachment exceeds the byte limit");
        bytes.assign(owned.begin(), owned.end());
      }
      byte_count = bytes.size();
      encoded = adapter::encode_upload(
          std::move(bytes), metadata.filename.value_or("upload.bin"),
          metadata.mime_type.value_or("application/octet-stream"));
    } catch (const core::FileReadError &error) {
      co_return bot::failed_operation<UploadedAsset>(
          error.failure() == core::FileReadFailure::OverLimit
              ? Code::MediaTooLarge
              : Code::InvalidRequest,
          "Satori attachment could not be read within the supplied limits");
    } catch (const boost::system::system_error &error) {
      co_return bot::failed_operation<UploadedAsset>(
          error.code() == asio::error::operation_aborted ? Code::Cancelled
                                                         : Code::InvalidRequest,
          "Satori attachment preparation was interrupted");
    } catch (const std::exception &) {
      co_return bot::failed_operation<UploadedAsset>(
          Code::InvalidRequest, "Invalid Satori attachment");
    }
    if (!self->available())
      co_return bot::failed_operation<UploadedAsset>(
          Code::Cancelled, "Satori transport is closed");
    try {
      const auto path = self->path(adapter::upload_method);
      const auto headers = self->headers(std::move(encoded.content_type));
      const auto response = co_await self->http->post(
          path, encoded.body, headers, adapter::maximum_wire_bytes);
      auto upload = adapter::decode_upload(response);
      if (!upload.ok())
        co_return UploadResult::failure(std::move(*upload.error));
      co_return UploadResult::success({std::move(*upload.value), byte_count});
    } catch (const net::HttpClientError &error) {
      co_return UploadResult::failure(adapter::transport_error(error));
    } catch (const std::exception &) {
      co_return bot::failed_operation<UploadedAsset>(
          Code::TransportFailure, "Satori upload did not complete", false,
          bot::SubmissionSafety::PossiblySubmitted);
    }
  }

  // Caller holds the authority mutex. Compare the entire binary receipt, not
  // just the map key; reject retired origins even if a receipt is still stored.
  auto lookup(const bot::MediaRef &media) const
      -> const satori::bot::detail::ReceivedMediaStore::Receipt * {
    if (stopped || !session_ready)
      return nullptr;
    const auto *receipt = receipts.resolve(media);
    return receipt && cache->matches_observed_user(receipt->origin, self_user)
               ? receipt
               : nullptr;
  }
  static auto read_media(std::shared_ptr<State> self,
                         bot::ReadMediaRequest request)
      -> asio::awaitable<MediaResult> {
    const auto unknown = [] {
      return bot::failed_operation<bot::MediaBlob>(
          Code::InvalidRequest, "Satori media receipt is unknown or expired");
    };
    try {
      request.validate();
      if (request.media.installation != self->installation)
        co_return unknown();
      const auto id = std::get<bot::SatoriMediaId>(request.media.id);
      std::string path;
      {
        std::lock_guard lock(self->mutex);
        const auto *receipt = self->lookup(request.media);
        if (!receipt)
          co_return unknown();
        path = receipt->path;
      }
      const auto eligible = [self, media = request.media] {
        std::lock_guard lock(self->mutex);
        return self->lookup(media) != nullptr;
      };
      auto response = co_await net::detail::HttpCallAccess::get_until(
          *self->http, std::move(path), {}, request.maximum_bytes,
          Clock::now() + self->config.action_timeout, eligible);
      if (response.error == asio::error::message_size)
        co_return bot::failed_operation<bot::MediaBlob>(
            Code::MediaTooLarge, "Satori media exceeds the byte limit");
      if (response.error == asio::error::operation_aborted)
        co_return bot::failed_operation<bot::MediaBlob>(
            Code::Cancelled, "Satori media download was cancelled");
      if (response.error || !response.response_complete ||
          response.status_code != 200)
        co_return bot::failed_operation<bot::MediaBlob>(
            Code::TransportFailure, "Satori media could not be downloaded");
      if (response.body.empty() || response.body.size() > request.maximum_bytes)
        co_return bot::failed_operation<bot::MediaBlob>(
            Code::MalformedResponse, "Satori returned invalid media");
      bot::MediaMetadata metadata;
      metadata.size_bytes = response.body.size();
      bot::MediaBlob blob{
          {{response.body.begin(), response.body.end()}, std::move(metadata)},
          adapter::portable_media_kind(id.kind),
          std::nullopt};
      std::lock_guard lock(self->mutex);
      if (!self->lookup(request.media))
        co_return unknown();
      co_return MediaResult::success(std::move(blob));
    } catch (const std::invalid_argument &) {
      co_return unknown();
    } catch (const boost::system::system_error &error) {
      co_return bot::failed_operation<bot::MediaBlob>(
          error.code() == asio::error::operation_aborted
              ? Code::Cancelled
              : Code::TransportFailure,
          "Satori media download was interrupted");
    } catch (const std::exception &) {
      co_return bot::failed_operation<bot::MediaBlob>(
          Code::TransportFailure, "Satori media could not be downloaded");
    }
  }

  asio::io_context &ioc;
  asio::strand<asio::io_context::executor_type> strand;
  asio::steady_timer reconnect;
  std::shared_ptr<Session> session; // Strand only.
  const configuration::Connection config;
  const bot::BotInstallationRef installation;
  const bot::UserRef self_user;
  std::shared_ptr<core::BoundedFileReader> reader;
  std::unique_ptr<net::HttpClient> http;
  std::shared_ptr<core::SelfIdentityCache> cache;
  // Native authority -> cache. Neither cache hooks nor callbacks may wait
  // on other executors or acquire locks that reverse that ordering.
  mutable std::recursive_mutex mutex;
  std::shared_ptr<const EventCallback> event_callback;
  satori::bot::detail::ReceivedMediaStore receipts;
  std::optional<std::uint64_t> sequence;
  bool started{};
  bool stopped{};
  bool session_ready{};
};

SatoriConnectionManager::SatoriConnectionManager(
    asio::io_context &ioc, configuration::Connection config,
    bot::BotInstallationRef installation,
    std::shared_ptr<core::BoundedFileReader> reader)
    : state_(std::make_shared<State>(
          ioc, std::move(config), std::move(installation), std::move(reader))) {
  state_->install_loader();
}
SatoriConnectionManager::~SatoriConnectionManager() { stop(); }
void SatoriConnectionManager::start(EventCallback callback) {
  state_->start(std::move(callback));
}
void SatoriConnectionManager::stop() noexcept { state_->stop(); }
auto SatoriConnectionManager::ready() const -> bool { return state_->ready(); }
auto SatoriConnectionManager::identity() const
    -> std::shared_ptr<core::SelfIdentityCache> {
  return state_->cache;
}
auto SatoriConnectionManager::rpc(adapter::RpcRequest request)
    -> asio::awaitable<adapter::DecodedRpc> {
  return State::rpc(state_, std::move(request));
}
auto SatoriConnectionManager::upload(
    std::variant<bot::LocalFile, bot::BytesSource> source,
    std::size_t maximum_bytes) -> asio::awaitable<UploadResult> {
  return State::upload(state_, std::move(source), maximum_bytes);
}
auto SatoriConnectionManager::read_media(bot::ReadMediaRequest request)
    -> asio::awaitable<MediaResult> {
  return State::read_media(state_, std::move(request));
}
} // namespace obcx::satori::network
