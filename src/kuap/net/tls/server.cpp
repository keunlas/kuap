#include <kuap/net/tls/server.h>

#include <cstdlib>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>

namespace {

/// Returns a required environment variable or throws when it is empty.
std::string required_env(const char* name) {
  const char* value = std::getenv(name);
  if (!value || value[0] == '\0') {
    throw std::runtime_error(std::string("missing environment variable: ") +
                             name);
  }
  return value;
}

/// Creates a mutual-TLS 1.3 context from the configured environment variables.
std::shared_ptr<asio::ssl::context> make_tls_context() {
  const auto certificate_chain = required_env("KEUNLAS_LOCALHOST_CRT");
  const auto private_key = required_env("KEUNLAS_LOCALHOST_KEY");
  const auto verify_ca = required_env("KEUNLAS_CA");

  auto context =
      std::make_shared<asio::ssl::context>(asio::ssl::context::tls_server);
  auto* native = context->native_handle();
  if (SSL_CTX_set_min_proto_version(native, TLS1_3_VERSION) != 1 ||
      SSL_CTX_set_max_proto_version(native, TLS1_3_VERSION) != 1) {
    throw std::runtime_error("TLS context: TLS 1.3 is not available");
  }

  std::error_code ec;
  context->use_certificate_chain_file(certificate_chain, ec);
  if (ec) {
    throw std::runtime_error("TLS certificate chain: " + ec.message());
  }
  context->use_private_key_file(private_key, asio::ssl::context::pem, ec);
  if (ec) throw std::runtime_error("TLS private key: " + ec.message());
  if (SSL_CTX_check_private_key(native) != 1) {
    throw std::runtime_error("TLS private key does not match certificate");
  }

  context->load_verify_file(verify_ca, ec);
  if (ec) throw std::runtime_error("TLS verify CA: " + ec.message());
  context->set_verify_mode(asio::ssl::verify_peer |
                           asio::ssl::verify_fail_if_no_peer_cert);
  return context;
}

}  // namespace

namespace kuap::net::tls {

server::server(eventloop* base_loop, uint16_t port, int n_threads,
               std::chrono::steady_clock::duration handshake_timeout)
    : base_loop_(base_loop),
      loop_pool_(base_loop_, n_threads),
      context_(make_tls_context()),
      acceptor_(base_loop_->io_ctx()),
      handshake_timeout_(handshake_timeout) {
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
  auto loop = loop_pool_.next_loop();
  acceptor_.async_accept(asio::bind_cancellation_slot(
      cancel_sig_.slot(),
      [this, loop](const std::error_code& ec, asio::ip::tcp::socket socket) {
        if (ec || !accepting_.load(std::memory_order_acquire)) return;

        if (loop == base_loop_) {
          auto tls_transport =
              std::make_shared<transport>(std::move(socket), context_);
          arm_accept();
          start_handshake(loop, std::move(tls_transport));
          return;
        }

        asio::ip::tcp::socket worker_socket(loop->io_ctx());
        asio::error_code assign_ec;
        worker_socket.assign(asio::ip::tcp::v4(), socket.native_handle(),
                             assign_ec);
        if (assign_ec) {
          arm_accept();
          return;
        }
        socket.release();
        auto tls_transport =
            std::make_shared<transport>(std::move(worker_socket), context_);
        arm_accept();
        start_handshake(loop, std::move(tls_transport));
      }));
}

void server::start_handshake(eventloop* loop,
                             std::shared_ptr<transport> transport) {
  loop->post([this, loop, transport = std::move(transport),
              timeout = handshake_timeout_] {
    auto timer = std::make_shared<asio::steady_timer>(loop->io_ctx());
    auto finished = std::make_shared<bool>(false);
    timer->expires_after(timeout);
    timer->async_wait([transport, timer, finished](const std::error_code& ec) {
      if (ec || *finished) return;
      *finished = true;
      transport->cancel();
      transport->close();
    });
    transport->async_handshake(
        [this, loop, transport, timer, finished](const std::error_code& ec) {
          if (*finished) {
            transport->close();
            return;
          }
          *finished = true;
          timer->cancel();
          if (ec) {
            transport->close();
            return;
          }
          auto conn = std::make_shared<connection>(loop, transport);
          on_connection_accepted(conn);
        });
  });
}

void server::on_connection_accepted(const connection_ptr& conn) {
  if (on_connection_) conn->set_on_connection(on_connection_);
  if (on_stream_) conn->set_on_stream(on_stream_);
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
      [this](const connection_ptr& current) { on_connection_close(current); });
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

}  // namespace kuap::net::tls
