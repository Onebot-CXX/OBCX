#include "onebot11/network/http/connection_manager.hpp"
#include "../../bot/standard_event_codec.hpp"
#include "../../bot/standard_event_context.hpp"
#include "../../bot/standard_execution_codec.hpp"
#include "common/logger.hpp"
#include "core/bot/operation_error.hpp"
#include "core/bot/validation.hpp"
#include "network/http_call.hpp"
#include "onebot11/adapter/native_fields.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <boost/asio/bind_cancellation_slot.hpp>
#include <boost/asio/cancellation_signal.hpp>
#include <boost/asio/co_spawn.hpp>
#include <boost/asio/dispatch.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/post.hpp>
#include <boost/asio/redirect_error.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/asio/strand.hpp>
#include <boost/asio/this_coro.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <cmath>
#include <limits>
#include <mutex>
#include <nlohmann/json.hpp>
#include <openssl/crypto.h>
#include <openssl/hmac.h>
#include <set>
#include <utility>

namespace obcx::network {

using json = nlohmann::json;
namespace st = obcx::onebot11::bot::standard;
using asio::ip::tcp;

namespace {
constexpr std::size_t maximum_event_sessions = 64;
constexpr unsigned event_header_limit = 64 * 1024;
constexpr auto maximum_event_body_bytes = obcx::bot::detail::bot_maximum_bytes;
constexpr auto maximum_in_flight_event_bytes = 2 * maximum_event_body_bytes;
constexpr st::ValueLimits event_value_limits{
    .maximum_bytes = maximum_event_body_bytes,
    .maximum_nodes = obcx::bot::detail::bot_maximum_items,
    .maximum_depth = 32,
    .maximum_text_bytes = maximum_event_body_bytes};
using Sha1Digest = std::array<unsigned char, 20>;

constexpr auto hex_digit(char ch) -> int {
  if (ch >= '0' && ch <= '9')
    return ch - '0';
  if (ch >= 'a' && ch <= 'f')
    return ch - 'a' + 10;
  if (ch >= 'A' && ch <= 'F')
    return ch - 'A' + 10;
  return -1;
}

auto decode_signature(beast::string_view signature)
    -> std::optional<Sha1Digest> {
  constexpr beast::string_view prefix = "sha1=";
  Sha1Digest received;
  if (!signature.starts_with(prefix) ||
      signature.size() != prefix.size() + 2 * received.size())
    return std::nullopt;
  signature.remove_prefix(prefix.size());
  for (std::size_t i = 0; i < received.size(); ++i) {
    const auto high = hex_digit(signature[2 * i]);
    const auto low = hex_digit(signature[2 * i + 1]);
    if (high < 0 || low < 0)
      return std::nullopt;
    received[i] = static_cast<unsigned char>(high * 16 + low);
  }
  return received;
}

auto signature_matches(const Sha1Digest &received, const std::string &secret,
                       std::string_view body) -> bool {
  if (secret.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
    return false;
  std::array<unsigned char, EVP_MAX_MD_SIZE> digest;
  unsigned digest_size = 0;
  return HMAC(EVP_sha1(), secret.data(), static_cast<int>(secret.size()),
              reinterpret_cast<const unsigned char *>(body.data()), body.size(),
              digest.data(), &digest_size) != nullptr &&
         digest_size == received.size() &&
         CRYPTO_memcmp(digest.data(), received.data(), received.size()) == 0;
}

auto is_json_media_type(beast::string_view value) -> bool {
  value = value.substr(0, value.find(';'));
  const auto first = value.find_first_not_of(" \t");
  return first != beast::string_view::npos &&
         beast::iequals(
             value.substr(first, value.find_last_not_of(" \t") - first + 1),
             "application/json");
}

auto read_error_status(beast::error_code error) -> std::optional<http::status> {
  if (error == http::error::body_limit)
    return http::status::payload_too_large;
  if (error == http::error::header_limit ||
      error == http::error::buffer_overflow)
    return http::status::request_header_fields_too_large;
  if (error.category() == make_error_code(http::error::bad_method).category() &&
      error != http::error::end_of_stream)
    return http::status::bad_request;
  return std::nullopt;
}
auto event_category(const json &event, const char *key) -> std::string_view {
  const auto field = event.find(key);
  if (field == event.end() || !field->is_string())
    return {};
  const auto &category = field->get_ref<const std::string &>();
  if (std::ranges::any_of(
          category, [](unsigned char ch) { return ch <= ' ' || ch == 0x7f; }))
    return {};
  return category;
}

template <typename Integer>
auto event_integer(const json &event, const char *key)
    -> std::optional<Integer> {
  const auto field = event.find(key);
  if (field == event.end() || !field->is_number_integer())
    return std::nullopt;
  if (field->is_number_unsigned()) {
    const auto number = field->get<std::uint64_t>();
    if (std::in_range<Integer>(number))
      return static_cast<Integer>(number);
  } else {
    const auto number = field->get<std::int64_t>();
    if (std::in_range<Integer>(number))
      return static_cast<Integer>(number);
  }
  return std::nullopt;
}

auto positive_identity(const json &event, std::string_view key) -> bool {
  const auto id = adapter::onebot11::numeric_identity(event, key);
  return id && *id != "0" && !id->starts_with('-');
}

auto valid_event_envelope(const json &event) -> bool {
  if (!st::detail::StandardEventAccess::event_candidate(event))
    return false;
  const auto category = event_category(event, "post_type");
  const auto time = event_integer<std::int64_t>(event, "time");
  if (category.empty() || !time || !positive_identity(event, "self_id"))
    return false;
  // Match the legacy adapter's floating-point tick calculation, but check
  // the range before it casts to the clock's signed integral representation.
  using Clock = std::chrono::system_clock::duration;
  using FloatTicks = std::chrono::duration<double, Clock::period>;
  const auto ticks = std::chrono::duration_cast<FloatTicks>(
                         std::chrono::duration<double>(*time))
                         .count();
  const auto tick_bound =
      std::ldexp(1.0, std::numeric_limits<Clock::rep>::digits);
  if (!(ticks >= -tick_bound && ticks < tick_bound))
    return false;
  if (category == "message" || category == "message_sent") {
    // Even a provider message subtype without a typed schema can enter the
    // legacy converter, so never pass a malformed font to its numeric cast.
    const auto type = event_category(event, "message_type");
    using Font = decltype(common::MessageEvent::font);
    if (type.empty() ||
        (event.contains("font") && !event_integer<Font>(event, "font")))
      return false;
    if (type == "private" || type == "group") {
      const auto message = event.find("message");
      if (!positive_identity(event, "user_id") ||
          !adapter::onebot11::numeric_identity(event, "message_id") ||
          (type == "group" && !positive_identity(event, "group_id")) ||
          message == event.end() ||
          (!message->is_array() && !message->is_string()))
        return false;
    }
    return true;
  }
  if (category == "notice")
    return !event_category(event, "notice_type").empty();
  if (category == "request")
    return !event_category(event, "request_type").empty();
  if (category == "meta_event") {
    const auto type = event_category(event, "meta_event_type");
    using Interval = decltype(common::HeartbeatEvent::interval);
    return !type.empty() &&
           (type != "heartbeat" || !event.contains("interval") ||
            event_integer<Interval>(event, "interval"));
  }
  // Extensions can have their own category and need not have a typed
  // projection.
  return true;
}

auto parse_action(std::string_view action_payload)
    -> std::pair<std::string, std::string> {
  if (action_payload.find('\0') != std::string::npos)
    throw std::invalid_argument("OneBot HTTP action must be a JSON object");
  const auto payload = json::parse(action_payload, nullptr, false);
  if (!payload.is_object())
    throw std::invalid_argument("OneBot HTTP action must be a JSON object");
  const auto action = payload.find("action");
  if (action == payload.end() || !action->is_string())
    throw std::invalid_argument("OneBot HTTP action name is required");
  const auto &name = action->get_ref<const std::string &>();
  if (name.empty() || name == "." || name == ".." ||
      !std::ranges::all_of(name, [](char ch) {
        return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
               (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' || ch == '-';
      }))
    throw std::invalid_argument("OneBot HTTP action name is invalid");
  const auto params = payload.find("params");
  if (params != payload.end() && !params->is_object())
    throw std::invalid_argument(
        "OneBot HTTP action params must be a JSON object");
  return {"/" + name, params == payload.end() ? "{}" : params->dump()};
}
} // namespace

struct HttpConnectionManager::ConnectionState {
  struct EventListener;

  explicit ConnectionState(
      std::shared_ptr<adapter::onebot11::ProtocolAdapter> protocol)
      : adapter(std::move(protocol)) {}

  auto current(std::uint64_t expected_epoch) const -> bool {
    return connected && epoch == expected_epoch;
  }

  auto process_event(std::string_view wire, std::uint64_t expected_epoch,
                     const std::optional<core::SelfIdentityOrigin> &origin)
      -> http::status {
    const std::lock_guard lock(mutex);
    if (!current(expected_epoch))
      return http::status::service_unavailable;

    json document;
    try {
      if (standard_events) {
        auto frame = st::detail::StandardEventAccess::receive(
            *standard_events, wire, st::detail::EventIngressMode::EventOnly);
        if (frame.disposition !=
            st::detail::EventIngressDisposition::EventCompatible)
          return http::status::bad_request;
        document = std::move(frame.document);
      } else {
        document =
            st::detail::parse_standard_event_frame(wire, event_value_limits);
      }
      // HTTP POST carries one event object, never a batch or an API response.
      // Match WebSocket admission: unsupported typed projections do not block
      // legacy conversion.
      if (!valid_event_envelope(document))
        return http::status::bad_request;
    } catch (const std::invalid_argument &) {
      return http::status::bad_request;
    }

    const auto category = event_category(document, "post_type");
    std::optional<common::Event> event;
    if (category == "message" || category == "notice" ||
        category == "request" || category == "meta_event") {
      // Numeric time/font/interval have already been checked. The adapter
      // checks the IDs it will pass to the legacy JSON numeric helpers.
      event = adapter->convert_event(document);
      if (!event)
        return http::status::bad_request;
    }
    if (standard_events)
      st::detail::StandardEventAccess::admit(*standard_events,
                                             std::move(document), origin);
    if (event && event_callback)
      (void)event_callback(*event, origin);
    return http::status::no_content;
  }

  static auto send_action(std::shared_ptr<ConnectionState> state,
                          std::string payload, std::uint64_t expected_epoch)
      -> asio::awaitable<std::string>;
  static auto send_profile(std::shared_ptr<ConnectionState> state,
                           std::string payload, std::uint64_t expected_epoch,
                           core::SelfIdentityOrigin origin,
                           onebot11::OriginValidation validate,
                           onebot11::ProfilePublication publish)
      -> asio::awaitable<core::SelfIdentityCache::Result>;

  std::recursive_mutex mutex;
  std::atomic_uint64_t epoch{};
  std::atomic_bool connected{false};
  std::shared_ptr<HttpClient> client;
  common::ConnectionConfig config;
  const std::shared_ptr<adapter::onebot11::ProtocolAdapter> adapter;
  std::shared_ptr<EventListener> listener;
  std::shared_future<void> event_shutdown;
  EventCallback event_callback;
  std::shared_ptr<st::StandardEventCapabilityV1> standard_events;
  onebot11::OriginCapture origin_capture;
};

struct HttpConnectionManager::ConnectionState::EventListener {
  using Stream = beast::tcp_stream;
  using Parser = http::request_parser<http::string_body>;

  // Only the listener strand accesses this ledger. Limit aggregate body
  // buffering independently of the number of open connections.
  struct BodyReservation {
    std::size_t &in_flight;
    const std::size_t bytes;

    BodyReservation(std::size_t &in_flight, std::size_t bytes)
        : in_flight(in_flight), bytes(bytes) {
      in_flight += bytes;
    }
    BodyReservation(const BodyReservation &) = delete;
    auto operator=(const BodyReservation &) -> BodyReservation & = delete;
    ~BodyReservation() { in_flight -= bytes; }
  };

  EventListener(asio::io_context &ioc, EventListenerConfig config,
                std::uint64_t epoch)
      : strand(asio::make_strand(ioc)), acceptor(strand), retry_timer(strand),
        config(std::move(config)), epoch(epoch) {
    const tcp::endpoint endpoint(asio::ip::make_address(this->config.host),
                                 this->config.port);
    acceptor.open(endpoint.protocol());
    acceptor.set_option(tcp::acceptor::reuse_address(true));
    acceptor.bind(endpoint);
    acceptor.listen(asio::socket_base::max_listen_connections);
  }

  static auto stop(std::shared_ptr<EventListener> self)
      -> std::shared_future<void> {
    // The caller holds ConnectionState::mutex, which also guards accept
    // initiation. Release the port even if the executor isn't running yet.
    beast::error_code ignored;
    self->acceptor.close(ignored);
    auto completion = self->drained.get_future().share();
    asio::dispatch(self->strand, [self] {
      self->retry_timer.cancel();
      for (const auto &stream : self->sessions)
        stream->close();
      self->stopping = true;
      self->finish_if_drained();
    });
    return completion;
  }

  void finish_if_drained() {
    if (stopping && !accept_or_retry_pending && sessions.empty()) {
      stopping = false; // Complete exactly once.
      drained.set_value();
    }
  }

  static void accept_next(std::shared_ptr<EventListener> self,
                          std::shared_ptr<ConnectionState> state) {
    const std::lock_guard lock(state->mutex);
    if (!state->current(self->epoch)) {
      self->finish_if_drained();
      return;
    }
    self->acceptor.async_accept(
        [self, state](beast::error_code error, tcp::socket socket) {
          self->accept_or_retry_pending = false;
          if (!state->current(self->epoch)) {
            beast::error_code ignored;
            socket.close(ignored);
            self->finish_if_drained();
            return;
          }
          if (error) {
            OBCX_WARN("OneBot HTTP event accept failed: {}", error.message());
            self->retry_timer.expires_after(std::chrono::seconds(1));
            self->retry_timer.async_wait(
                [self, state](beast::error_code wait_error) {
                  self->accept_or_retry_pending = false;
                  if (!wait_error)
                    accept_next(self, state);
                  else
                    self->finish_if_drained();
                });
            self->accept_or_retry_pending = true;
            return;
          }
          if (self->sessions.size() < maximum_event_sessions) {
            auto stream = std::make_shared<Stream>(std::move(socket));
            self->sessions.insert(stream);
            asio::co_spawn(self->strand, serve(self, state, stream),
                           [self, stream](std::exception_ptr failure) {
                             stream->close();
                             self->sessions.erase(stream);
                             if (failure)
                               OBCX_WARN("OneBot HTTP event session failed");
                             self->finish_if_drained();
                           });
          }
          // At capacity the unclaimed socket closes without starting a session.
          accept_next(self, state);
        });
    self->accept_or_retry_pending = true;
  }

  auto check_headers(const Parser::value_type &request,
                     std::optional<Sha1Digest> &signature) const
      -> std::optional<http::status> {
    if (request.method() != http::verb::post)
      return http::status::method_not_allowed;
    const auto target = request.target();
    if (target.substr(0, target.find('?')) != config.path)
      return http::status::not_found;
    if (request.count(http::field::content_type) != 1 ||
        !is_json_media_type(request[http::field::content_type]))
      return http::status::unsupported_media_type;
    if (!config.secret.empty()) {
      const auto count = request.count("X-Signature");
      if (count == 0)
        return http::status::unauthorized;
      if (count != 1 || !(signature = decode_signature(request["X-Signature"])))
        return http::status::forbidden;
    }
    return std::nullopt;
  }

  static auto read_event(EventListener &listener, ConnectionState &state,
                         Stream &stream, beast::flat_buffer &buffer,
                         Parser &parser,
                         const std::optional<core::SelfIdentityOrigin> &origin)
      -> asio::awaitable<std::optional<http::status>> {
    auto &request = parser.get();
    std::optional<Sha1Digest> signature;
    if (auto error = listener.check_headers(request, signature))
      co_return error;

    const auto expect = request[http::field::expect];
    if (!expect.empty() &&
        (request.version() != 11 || !beast::iequals(expect, "100-continue")))
      co_return http::status::expectation_failed;

    // Beast has already checked Content-Length against body_limit. Chunked
    // requests reserve their worst case and Beast limits decoded chunk bytes.
    const auto bytes =
        static_cast<std::size_t>(parser.content_length().value_or(
            parser.chunked() ? maximum_event_body_bytes : 0));
    if (bytes > maximum_in_flight_event_bytes - listener.in_flight_body_bytes)
      co_return http::status::service_unavailable;
    const BodyReservation reservation{listener.in_flight_body_bytes, bytes};

    beast::error_code error;
    if (!expect.empty() && !parser.is_done()) {
      const http::response<http::empty_body> interim{http::status::continue_,
                                                     request.version()};
      stream.expires_after(listener.config.read_timeout);
      co_await http::async_write(
          stream, interim, asio::redirect_error(asio::use_awaitable, error));
      if (error)
        co_return std::nullopt;
      stream.expires_after(listener.config.read_timeout);
    }
    co_await http::async_read(stream, buffer, parser,
                              asio::redirect_error(asio::use_awaitable, error));
    if (error)
      co_return read_error_status(error);
    // Chunk trailers must not add a second copy of a singleton field.
    if (request.count(http::field::content_type) != 1)
      co_return http::status::unsupported_media_type;
    const auto &wire = request.body();
    if (signature &&
        (request.count("X-Signature") != 1 ||
         !signature_matches(*signature, listener.config.secret, wire)))
      co_return http::status::forbidden;
    co_return state.process_event(wire, listener.epoch, origin);
  }

  static auto serve(std::shared_ptr<EventListener> self,
                    std::shared_ptr<ConnectionState> state,
                    std::shared_ptr<Stream> stream) -> asio::awaitable<void> {
    std::optional<core::SelfIdentityOrigin> origin;
    {
      const std::lock_guard lock(state->mutex);
      if (!state->current(self->epoch))
        co_return;
      // Do not rebase an in-flight report onto a different login identity.
      if (state->origin_capture)
        origin = state->origin_capture();
    }

    beast::error_code error;
    std::optional<http::status> status;
    unsigned version;
    {
      // Bound read-ahead and release the parser's body before writing.
      beast::flat_buffer buffer{event_header_limit};
      Parser parser;
      parser.header_limit(event_header_limit);
      parser.body_limit(maximum_event_body_bytes);
      stream->expires_after(self->config.read_timeout);
      co_await http::async_read_header(
          *stream, buffer, parser,
          asio::redirect_error(asio::use_awaitable, error));
      version = parser.get().version() == 10 ? 10u : 11u;
      if (error)
        status = read_error_status(error);
      else
        status =
            co_await read_event(*self, *state, *stream, buffer, parser, origin);
    }
    if (!status || !state->current(self->epoch))
      co_return;

    http::response<http::empty_body> response{*status, version};
    response.set(http::field::connection, "close");
    if (*status == http::status::method_not_allowed)
      response.set(http::field::allow, "POST");
    if (*status == http::status::unauthorized)
      response.set(http::field::www_authenticate,
                   R"(OneBot-HMAC algorithm="sha1")");
    if (*status != http::status::no_content)
      response.content_length(0);
    stream->expires_after(self->config.read_timeout);
    co_await http::async_write(
        *stream, response, asio::redirect_error(asio::use_awaitable, error));
    if (!error)
      stream->socket().shutdown(tcp::socket::shutdown_send, error);
  }

  asio::strand<asio::io_context::executor_type> strand;
  tcp::acceptor acceptor;
  asio::steady_timer retry_timer;
  const EventListenerConfig config;
  const std::uint64_t epoch;
  // Strand-owned operations and shutdown bookkeeping.
  std::set<std::shared_ptr<Stream>> sessions;
  std::size_t in_flight_body_bytes{};
  std::promise<void> drained;
  bool accept_or_retry_pending{};
  bool stopping{};
};

// All asynchronous standard work owns this lease. No manager pointer survives
// the synchronous wrapper; the connection/cache/state lock order is one-way.
struct HttpConnectionManager::StandardRequest {
  using FailureKind = st::detail::StandardTransportFailureKind;

  StandardRequest(std::shared_ptr<ConnectionState> connection_state,
                  std::shared_ptr<st::detail::StandardCallState> call_state,
                  std::shared_ptr<core::SelfIdentityCache> identity_owner,
                  core::SelfIdentityOrigin original_origin)
      : connection(std::move(connection_state)), call(std::move(call_state)),
        identity(std::move(identity_owner)),
        origin(std::move(original_origin)) {}

  auto with_authority(const std::function<void()> &capture) -> bool {
    const std::lock_guard lock{connection->mutex};
    if (!connection->connected || connection->epoch != epoch ||
        connection->client != client || !client || !identity)
      return false;
    return identity->observe_user_and_capture(origin, std::nullopt, capture)
        .accepted();
  }

  auto admit() -> bool {
    bool committed = false;
    bool capture_failed = false;
    const auto current = with_authority([&]() noexcept {
      try {
        committed = call->try_commit_write();
      } catch (...) {
        // The cache capture contract is no-throw/no-reentry. A failed capture
        // never authorizes the driver, and never erases checkpoint evidence.
        capture_failed = true;
      }
    });
    if (!current)
      (void)call->try_fail_before_commit(
          {FailureKind::ConnectionRetired, asio::error::operation_aborted});
    else if (capture_failed)
      (void)call->try_fail_before_commit(
          {FailureKind::TransportError, asio::error::invalid_argument});
    return current && committed;
  }

  void cancel(asio::cancellation_type_t type) {
    if (type == asio::cancellation_type::none)
      return;
    cancelled = true;
    // Revoke admission synchronously, BEFORE forwarding to the real operation.
    // After commitment only its first-terminal value completion arbitrates.
    (void)call->try_fail_before_commit(
        {FailureKind::Cancelled, asio::error::operation_aborted});
    forwarding.emit(type);
  }

  void fail(boost::system::error_code error) {
    auto kind = FailureKind::TransportError;
    if (cancelled)
      kind = FailureKind::Cancelled;
    else if (!with_authority([] {}))
      kind = FailureKind::ConnectionRetired;
    else if (std::chrono::steady_clock::now() >= call->deadline())
      kind = FailureKind::DeadlineExceeded;
    // A connect timeout or generic message_size alone proves neither overall
    // deadline expiry nor native JSON body excess. Preserve the actual code.
    (void)call->try_fail({kind, error});
  }

  static auto perform(std::shared_ptr<StandardRequest> self)
      -> asio::awaitable<void> {
    // co_spawn has its own cancellation domain. Do not alter the caller's
    // filters/throw policy, or lose an early cancellation before child binding.
    if (self->cancelled)
      co_return;
    co_await asio::this_coro::reset_cancellation_state(
        asio::enable_total_cancellation{});
    co_await asio::this_coro::throw_if_cancelled(false);
    auto result = co_await detail::HttpCallAccess::post_until(
        *self->client, std::move(self->path), std::move(self->parameters),
        std::move(self->headers), self->call->limits().maximum_response_bytes,
        self->call->deadline(), [self] { return self->admit(); });
    if (result.response_complete) {
      // First action after value completion: retain ALL statuses and the full
      // body. No late cancellation, authority or deadline check may discard it.
      (void)self->call->try_complete_reply(std::move(result.body),
                                           result.status_code);
      co_return;
    }
    self->fail(result.error);
  }

  static auto run(std::shared_ptr<StandardRequest> self)
      -> asio::awaitable<void> {
    if (self->call->terminal())
      co_return;
    const auto cancellation = co_await asio::this_coro::cancellation_state;
    const auto executor = co_await asio::this_coro::executor;
    auto slot = cancellation.slot();
    if (slot.has_handler())
      throw std::logic_error(
          "standard HTTP caller cancellation slot is occupied");

    // Installation, emission and clearing require the caller's Asio
    // serialization domain. No concurrent cancellation-signal misuse support.
    struct SlotCleanup {
      asio::cancellation_slot caller;
      std::shared_ptr<StandardRequest> owner;
      ~SlotCleanup() {
        caller.clear();
        owner->forwarding.slot().clear();
      }
    } cleanup{slot, self};
    if (slot.is_connected())
      slot.assign(
          [self](asio::cancellation_type_t type) { self->cancel(type); });
    if (cancellation.cancelled() != asio::cancellation_type::none) {
      // Do not emit into an unbound child and then start I/O as if replayed.
      self->cancel(cancellation.cancelled());
      co_return;
    }
    try {
      // The separate bound slot prevents use_awaitable/co_spawn from replacing
      // our interceptor. Joined completion owns both frames until HTTP ends.
      co_await asio::co_spawn(
          executor, perform(self),
          asio::bind_cancellation_slot(self->forwarding.slot(),
                                       asio::use_awaitable));
    } catch (const std::bad_alloc &) {
      throw;
    } catch (const boost::system::system_error &error) {
      self->fail(error.code());
    } catch (const std::exception &) {
      self->fail(boost::system::error_code{});
    }
  }

  std::shared_ptr<ConnectionState> connection;
  std::shared_ptr<st::detail::StandardCallState> call;
  std::shared_ptr<core::SelfIdentityCache> identity;
  core::SelfIdentityOrigin origin;
  std::shared_ptr<HttpClient> client;
  std::uint64_t epoch{};
  std::string path;
  std::string parameters;
  std::map<std::string, std::string> headers;
  asio::cancellation_signal forwarding;
  bool cancelled{false}; // caller execution domain, not the curl driver
};

auto HttpConnectionManager::send_standard_action(
    st::detail::NativeAction action, st::ExecutionMode mode,
    std::string parameters, std::shared_ptr<st::detail::StandardCallState> call,
    std::shared_ptr<core::SelfIdentityCache> identity,
    core::SelfIdentityOrigin origin) -> asio::awaitable<void> {
  if (!call)
    throw std::invalid_argument("standard HTTP call state is required");
  if (parameters.size() > call->limits().maximum_parameter_bytes)
    throw std::invalid_argument("standard HTTP parameters exceed byte limit");
  auto path = "/" + st::detail::native_action_name(action, mode);
  auto request = std::make_shared<StandardRequest>(
      connection_, std::move(call), std::move(identity), std::move(origin));
  request->path = std::move(path);
  request->parameters = std::move(parameters);
  {
    const std::lock_guard lock{connection_->mutex};
    request->client = connection_->client;
    request->epoch = connection_->epoch;
    request->headers["Content-Type"] = "application/json";
    request->headers["User-Agent"] = "OBCX/1.0";
    if (!connection_->config.access_token.empty())
      request->headers["Authorization"] =
          "Bearer " + connection_->config.access_token;
    if (!request->with_authority([] {}))
      (void)request->call->try_fail_before_commit(
          {StandardRequest::FailureKind::ConnectionRetired,
           asio::error::operation_aborted});
  }
  return StandardRequest::run(std::move(request));
}

auto HttpConnectionManager::send_file_query(
    obcx::onebot11::bot::detail::FileQueryKind kind, std::string parameters,
    std::shared_ptr<st::detail::StandardCallState> call,
    std::shared_ptr<core::SelfIdentityCache> identity,
    core::SelfIdentityOrigin origin) -> asio::awaitable<void> {
  if (!call || parameters.size() > call->limits().maximum_parameter_bytes)
    throw std::invalid_argument("QQ file HTTP query exceeds call bounds");
  const auto name = obcx::onebot11::bot::detail::file_query_name(kind);
  auto request = std::make_shared<StandardRequest>(
      connection_, std::move(call), std::move(identity), std::move(origin));
  request->path = "/" + std::string(name);
  request->parameters = std::move(parameters);
  {
    const std::lock_guard lock{connection_->mutex};
    request->client = connection_->client;
    request->epoch = connection_->epoch;
    request->headers["Content-Type"] = "application/json";
    request->headers["User-Agent"] = "OBCX/1.0";
    if (!connection_->config.access_token.empty())
      request->headers["Authorization"] =
          "Bearer " + connection_->config.access_token;
    if (!request->with_authority([] {}))
      (void)request->call->try_fail_before_commit(
          {StandardRequest::FailureKind::ConnectionRetired,
           asio::error::operation_aborted});
  }
  return StandardRequest::run(std::move(request));
}

HttpConnectionManager::HttpConnectionManager(
    asio::io_context &ioc,
    std::shared_ptr<adapter::onebot11::ProtocolAdapter> adapter)
    : ioc_(ioc),
      connection_(std::make_shared<ConnectionState>(std::move(adapter))) {
  if (!connection_->adapter)
    throw std::invalid_argument("OneBot HTTP protocol adapter is required");
}

HttpConnectionManager::~HttpConnectionManager() {
  try {
    shutdown();
  } catch (...) {
    OBCX_ERROR("Failed to shut down HTTP connection manager");
  }
}

void HttpConnectionManager::connect(const common::ConnectionConfig &config,
                                    EventListenerConfig event_config) {
  const std::lock_guard lock(connection_->mutex);
  if (connection_->connected)
    throw std::logic_error("QQ HTTP transport already connected");

  // Do not publish a new connection until the event endpoint can listen.
  const auto epoch = connection_->epoch.load() + 1;
  auto listener = std::make_shared<ConnectionState::EventListener>(
      ioc_, std::move(event_config), epoch);
  auto client = std::make_shared<HttpClient>(ioc_, config);
  connection_->config = config;
  connection_->client = std::move(client);
  connection_->listener = listener;
  connection_->epoch = epoch;
  connection_->connected = true;
  try {
    asio::post(listener->strand, [listener, state = connection_] {
      ConnectionState::EventListener::accept_next(listener, state);
    });
    if (connection_callback_)
      connection_callback_(true);
  } catch (...) {
    try {
      shutdown();
    } catch (...) {
      OBCX_ERROR("Failed to shut down HTTP connection manager");
    }
    throw;
  }
  if (connection_->current(epoch))
    OBCX_INFO("OneBot HTTP event listener started on {}:{}",
              listener->config.host, listener->config.port);
}

auto HttpConnectionManager::disconnect() -> std::shared_future<void> {
  return shutdown();
}

auto HttpConnectionManager::shutdown() -> std::shared_future<void> {
  const std::lock_guard lock(connection_->mutex);
  const bool connected = connection_->connected.exchange(false);
  ++connection_->epoch;
  // Revoke both leases before notifying external observers.
  if (auto listener = std::exchange(connection_->listener, nullptr))
    connection_->event_shutdown =
        ConnectionState::EventListener::stop(std::move(listener));
  auto completion = connection_->event_shutdown;
  if (auto client = std::exchange(connection_->client, nullptr))
    client->close();
  if (connected && connection_callback_)
    connection_callback_(false);
  if (connected)
    OBCX_INFO("OneBot HTTP connection disconnected");
  return completion;
}

auto HttpConnectionManager::is_connected() const -> bool {
  return connection_->connected.load();
}

auto HttpConnectionManager::send_action_and_wait_async(
    std::string action_payload, uint64_t /*echo_id*/,
    std::optional<std::uint64_t> expected_epoch)
    -> asio::awaitable<std::string> {
  return ConnectionState::send_action(
      connection_, std::move(action_payload),
      expected_epoch.value_or(connection_->epoch.load()));
}

auto HttpConnectionManager::ConnectionState::send_action(
    std::shared_ptr<ConnectionState> state, std::string payload,
    std::uint64_t expected_epoch) -> asio::awaitable<std::string> {
  auto [path, body] = parse_action(payload);
  std::shared_ptr<HttpClient> client;
  std::map<std::string, std::string> headers;
  detail::HttpDeadline deadline;
  {
    const std::lock_guard lock(state->mutex);
    if (!state->current(expected_epoch) || !state->client)
      throw std::runtime_error("HTTP originating connection retired");
    client = state->client;
    deadline = std::chrono::steady_clock::now() + state->config.action_timeout;
    headers["Content-Type"] = "application/json";
    headers["User-Agent"] = "OBCX/1.0";
    if (!state->config.access_token.empty())
      headers["Authorization"] = "Bearer " + state->config.access_token;
  }

  detail::HttpWriteEligibility eligible = [state, expected_epoch] {
    const std::lock_guard lock(state->mutex);
    return state->current(expected_epoch);
  };
  try {
    auto response = co_await detail::HttpCallAccess::post_until(
        *client, std::move(path), std::move(body), std::move(headers),
        client->response_body_limit(), deadline, std::move(eligible));
    if (!response.response_complete)
      throw boost::system::system_error(response.error);
    if (response.status_code < 200 || response.status_code >= 300)
      throw std::runtime_error(fmt::format("HTTP {}", response.status_code));
    co_return std::move(response.body);
  } catch (const std::exception &error) {
    OBCX_ERROR("OneBot API request failed: {}",
               obcx::bot::redact_bot_diagnostic(error.what()));
    throw;
  }
}

void HttpConnectionManager::set_standard_events(
    std::shared_ptr<obcx::onebot11::bot::standard::StandardEventCapabilityV1>
        events) {
  std::lock_guard lock(connection_->mutex);
  connection_->standard_events = std::move(events);
}
void HttpConnectionManager::set_event_callback(EventCallback callback) {
  std::lock_guard lock(connection_->mutex);
  connection_->event_callback = std::move(callback);
}

void HttpConnectionManager::set_origin_capture(
    onebot11::OriginCapture capture) {
  std::lock_guard lock(connection_->mutex);
  connection_->origin_capture = std::move(capture);
}
void HttpConnectionManager::set_connection_callback(
    std::function<void(bool)> callback) {
  std::lock_guard lock(connection_->mutex);
  connection_callback_ = std::move(callback);
}
auto HttpConnectionManager::send_profile_action(
    std::string payload, std::uint64_t /*echo*/,
    core::SelfIdentityOrigin origin, onebot11::OriginValidation validate,
    onebot11::ProfilePublication publish)
    -> asio::awaitable<core::SelfIdentityCache::Result> {
  return ConnectionState::send_profile(
      connection_, std::move(payload), connection_->epoch.load(),
      std::move(origin), std::move(validate), std::move(publish));
}

auto HttpConnectionManager::ConnectionState::send_profile(
    std::shared_ptr<ConnectionState> state, std::string payload,
    std::uint64_t expected_epoch, core::SelfIdentityOrigin origin,
    onebot11::OriginValidation validate, onebot11::ProfilePublication publish)
    -> asio::awaitable<core::SelfIdentityCache::Result> {
  {
    const std::lock_guard lock(state->mutex);
    if (!state->current(expected_epoch) || !state->client ||
        !validate(origin).accepted())
      co_return onebot11::retired_profile();
  }
  const auto response =
      co_await send_action(state, std::move(payload), expected_epoch);
  const std::lock_guard lock(state->mutex);
  if (!state->current(expected_epoch))
    co_return onebot11::retired_profile();
  // Native lock precedes cache lock; publisher validates and atomically
  // publishes with the original origin, never a freshly captured replacement.
  co_return publish(response, origin);
}

auto HttpConnectionManager::get_connection_type() const -> std::string {
  return "HTTP";
}

} // namespace obcx::network
