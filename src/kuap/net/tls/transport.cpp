#include <kuap/net/tls/transport.h>

#include <format>
#include <utility>

namespace kuap::net::tls {

transport::transport(asio::ip::tcp::socket socket,
                     std::shared_ptr<asio::ssl::context> context)
    : context_(std::move(context)),
      peer_addr_([&socket] {
        std::error_code ec;
        auto endpoint = socket.remote_endpoint(ec);
        if (ec) return std::string{};
        return std::format("{}:{}", endpoint.address().to_string(),
                           endpoint.port());
      }()),
      stream_(std::move(socket), *context_) {}

void transport::async_handshake(handshake_handler handler) {
  stream_.async_handshake(asio::ssl::stream_base::server, std::move(handler));
}

void transport::async_read_some(asio::mutable_buffer buffer,
                                io_handler handler) {
  stream_.async_read_some(buffer, std::move(handler));
}

void transport::async_write(std::vector<asio::const_buffer> buffers,
                            io_handler handler) {
  asio::async_write(stream_, buffers, std::move(handler));
}

void transport::async_shutdown_send(shutdown_handler handler) {
  stream_.async_shutdown(std::move(handler));
}

void transport::cancel() {
  std::error_code ignored;
  stream_.lowest_layer().cancel(ignored);
}

void transport::close() {
  std::error_code ignored;
  stream_.lowest_layer().close(ignored);
}

std::string transport::peer_addr() const { return peer_addr_; }

}  // namespace kuap::net::tls
