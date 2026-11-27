#pragma once

#include "network/detail/websocket_write_queue.hpp"

namespace obcx::network {

class WebsocketPeer {
public:
  using MessageHandler = std::function<void(const boost::system::error_code &,
                                            const std::string &)>;
  using MessageHandlerFactory = std::function<MessageHandler()>;
  using WriteEligibility = detail::WebsocketWriteQueue::WriteEligibility;

  virtual ~WebsocketPeer() = default;
  virtual auto send(std::string message, WriteEligibility eligible)
      -> boost::asio::awaitable<void> = 0;
  virtual auto close() -> boost::asio::awaitable<void> = 0;
};

} // namespace obcx::network
