#include <kuap/net/transport.h>

#include <format>
#include <utility>

namespace kuap::net {

transport::transport(asio::ip::tcp::socket socket)
    : socket_(std::move(socket)) {
  std::error_code ec;
  auto endpoint = socket_.remote_endpoint(ec);
  if (!ec) {
    peer_addr_ =
        std::format("{}:{}", endpoint.address().to_string(), endpoint.port());
  }
}

void transport::async_read_some(asio::mutable_buffer buffer,
                                io_handler handler) {
  socket_.async_read_some(buffer, std::move(handler));
}

void transport::async_write(std::vector<asio::const_buffer> buffers,
                            io_handler handler) {
  asio::async_write(socket_, buffers, std::move(handler));
}

void transport::async_shutdown_send(shutdown_handler handler) {
  auto executor = socket_.get_executor();
  std::error_code ec;
  socket_.shutdown(asio::ip::tcp::socket::shutdown_send, ec);
  asio::post(executor, [handler = std::move(handler), ec]() mutable {
    if (handler) handler(ec);
  });
}

void transport::cancel() {
  std::error_code ignored;
  socket_.cancel(ignored);
}

void transport::close() {
  std::error_code ignored;
  socket_.close(ignored);
}

std::string transport::peer_addr() const { return peer_addr_; }

}  // namespace kuap::net
