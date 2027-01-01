#include <kuap/net/server.h>

#include <stdexcept>
#include <utility>

namespace kuap::net {

server::server(eventloop* base_loop, uint16_t port, int n_threads)
    : base_loop_(base_loop),
      loop_pool_(base_loop_, n_threads),
      acceptor_(base_loop_->io_ctx()) {
  asio::ip::tcp::endpoint endpoint(asio::ip::tcp::v4(), port);
  asio::error_code ec;
  acceptor_.open(endpoint.protocol(), ec);
  if (ec) throw std::runtime_error("acceptor open: " + ec.message());
  acceptor_.set_option(asio::socket_base::reuse_address(true), ec);
  if (ec) throw std::runtime_error("acceptor reuse_address: " + ec.message());
  acceptor_.bind(endpoint, ec);
  if (ec) throw std::runtime_error("acceptor bind: " + ec.message());
  acceptor_.listen(asio::socket_base::max_listen_connections, ec);
  if (ec) throw std::runtime_error("acceptor listen: " + ec.message());
}

server::~server() { stop(); }

void server::start() {
  base_loop_->post([this] {
    if (started_) return;
    started_ = true;
    loop_pool_.start();
    arm_accept();
  });
}

void server::stop() {
  cancel_sig_.emit(asio::cancellation_type::terminal);
  asio::error_code ignored;
  acceptor_.cancel(ignored);
  acceptor_.close(ignored);
  loop_pool_.stop();
}

void server::set_on_connection(connection_cb cb) {
  on_connection_ = std::move(cb);
}

void server::set_on_stream(stream_cb cb) { on_stream_ = std::move(cb); }

void server::set_on_highwater(std::size_t highwater_mark, highwater_cb cb) {
  highwater_mark_ = highwater_mark;
  on_highwater_ = std::move(cb);
}

void server::set_on_write_complete(write_complete_cb cb) {
  on_write_complete_ = std::move(cb);
}

void server::arm_accept() {
  auto l = loop_pool_.next_loop();
  acceptor_.async_accept(
      asio::make_strand(l->io_ctx()),
      asio::bind_cancellation_slot(
          cancel_sig_.slot(),
          [this, l](const std::error_code& ec, asio::ip::tcp::socket sock) {
            if (!ec) {
              auto conn = std::make_shared<connection>(l, std::move(sock));
              on_connection_accepted(conn);
              arm_accept();
            }
          }));
}

void server::on_connection_accepted(const connection_ptr& conn) {
  if (on_connection_) {
    conn->set_on_connection(on_connection_);
  }
  if (on_stream_) {
    conn->set_on_stream(on_stream_);
  }
  if (on_highwater_) {
    conn->set_on_highwater(highwater_mark_, on_highwater_);
  } else {
    conn->highwater_mark() = highwater_mark_;
  }
  if (on_write_complete_) {
    conn->set_on_write_complete(on_write_complete_);
  }
  conn->set_on_close(
      [this](const connection_ptr& conn) { on_connection_close(conn); });
  conn->start();
}

void server::on_connection_close(const connection_ptr& conn) {}

}  // namespace kuap::net
