#include <kuap/net/server.h>

#include <mutex>
#include <stdexcept>
#include <unordered_set>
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
    accepting_.store(true, std::memory_order_release);
    arm_accept();
  });
}

void server::stop() {
  accepting_.store(false, std::memory_order_release);
  cancel_sig_.emit(asio::cancellation_type::terminal);
  asio::error_code ignored;
  acceptor_.cancel(ignored);
  acceptor_.close(ignored);

  {
    std::unordered_set<connection_ptr> to_close;
    {
      std::lock_guard<std::mutex> lock(connections_mutex_);
      to_close.swap(connections_);
    }
    for (auto& conn : to_close) {
      conn->force_close();
    }
  }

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

void server::set_on_input_limit(std::size_t input_limit,
                                input_limit_cb callback) {
  input_limit_ = input_limit;
  on_input_limit_ = std::move(callback);
}

void server::set_on_write_complete(write_complete_cb cb) {
  on_write_complete_ = std::move(cb);
}

void server::arm_accept() {
  if (!accepting_.load(std::memory_order_acquire)) return;
  auto l = loop_pool_.next_loop();
  // Keep the pending socket owned by the accepting loop. Once accepted, move
  // its native handle to a socket owned by l before handing it to connection.
  // This keeps cancellation safe even when the worker pool is stopped first.
  acceptor_.async_accept(asio::bind_cancellation_slot(
      cancel_sig_.slot(),
      [this, l](const std::error_code& ec, asio::ip::tcp::socket sock) {
        if (ec || !accepting_.load(std::memory_order_acquire)) return;

        if (l == base_loop_) {
          auto conn = std::make_shared<connection>(l, std::move(sock));
          arm_accept();
          on_connection_accepted(conn);
          return;
        }

        asio::ip::tcp::socket worker_socket(l->io_ctx());
        asio::error_code assign_ec;
        worker_socket.assign(asio::ip::tcp::v4(), sock.native_handle(),
                             assign_ec);
        if (!assign_ec) {
          sock.release();
          auto conn = std::make_shared<connection>(l, std::move(worker_socket));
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
  if (on_input_limit_) {
    conn->set_on_input_limit(input_limit_, on_input_limit_);
  }
  if (on_write_complete_) {
    conn->set_on_write_complete(on_write_complete_);
  }
  conn->set_on_close(
      [this](const connection_ptr& conn) { on_connection_close(conn); });
  {
    std::lock_guard<std::mutex> lock(connections_mutex_);
    connections_.insert(conn);
  }
  conn->start();
}

void server::on_connection_close(const connection_ptr& conn) {
  std::lock_guard<std::mutex> lock(connections_mutex_);
  connections_.erase(conn);
}

}  // namespace kuap::net
