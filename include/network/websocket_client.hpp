#pragma once

#include "network/detail/websocket_write_queue.hpp"

#include <boost/asio.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/websocket.hpp>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace obcx::network {

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace websocket = beast::websocket;
using tcp = asio::ip::tcp;

struct WebsocketConnectOptions {
  std::string host;
  std::string port;
  std::string target;
  bool use_tls;
  std::chrono::milliseconds connect_timeout;
  std::optional<std::string> access_token;
  std::size_t maximum_message_bytes;
};

/**
 * @brief 现代化WebSocket客户端
 *
 * 完全基于C++20协程(asio::awaitable)进行设计，负责底层的网络通信。
 * 实现了写入队列机制，确保线程安全和并发写入的正确性。
 */
class WebsocketClient : public std::enable_shared_from_this<WebsocketClient> {
public:
  // 定义一个回调函数类型，用于向上层传递收到的消息
  using MessageHandler =
      std::function<void(const beast::error_code &, const std::string &)>;
  using MessageHandlerFactory = std::function<MessageHandler()>;
  using WriteEligibility = detail::WebsocketWriteQueue::WriteEligibility;

  explicit WebsocketClient(asio::io_context &ioc);

  // on_connection receives establishment/errors, not message payloads. After
  // establishment notification, before_read creates one nonempty handler
  // immediately before each async_read; that handler stays fixed across the
  // await. Capturing policy/authority belongs to the caller, not this client.
  // Run and close must use the same serialized executor on the owning context.
  auto run(WebsocketConnectOptions options, MessageHandler on_connection,
           MessageHandlerFactory before_read) -> asio::awaitable<void>;

  auto run(std::string host, std::string port, std::string access_token,
           MessageHandler on_connection, MessageHandlerFactory before_read)
      -> asio::awaitable<void>;

  // Captures this shared-owned client and the current writer synchronously.
  // Absence of a writer is an error. Queue claim semantics
  // apply; acceptance is neither delivery nor prevention of later writes.
  auto send(std::string message, WriteEligibility eligible)
      -> asio::awaitable<void>;

  /**
   * @brief 异步关闭WebSocket连接。
   */
  auto close() -> asio::awaitable<void>;

  // Terminal, immediate cancellation for a failed session. Like close(),
  // call on the same serialized executor as run().
  void abort();

  /**
   * @brief 获取执行器
   */
  auto get_executor() -> asio::any_io_executor { return executor_; }

private:
  /**
   * @brief 启动写入器协程
   */
  struct Transport;
  void start_writer(std::shared_ptr<Transport> transport);

  /**
   * @brief 停止写入器协程
   */
  void stop_writer();

  asio::any_io_executor executor_;
  std::shared_ptr<Transport> transport_;
  bool close_requested_ = false;

  std::mutex write_queue_mutex_;
  std::shared_ptr<detail::WebsocketWriteQueue> write_queue_;
};

} // namespace obcx::network
