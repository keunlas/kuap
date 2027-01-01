#ifndef KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_TLS_SERVER_H_
#define KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_TLS_SERVER_H_

#include <kuap/net/server.h>
#include <kuap/net/tls/transport.h>

#include <asio.hpp>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_set>

namespace kuap::net::tls {

/**
 * @brief TLS 1.3 server that reuses kuap::net::connection for KUAP traffic.
 *
 * Accepted sockets complete a TLS handshake before their transport is handed
 * to connection. The acceptor runs on base_loop and connections are assigned
 * to worker loops when configured.
 */
class server final : public kuap::net::server_base {
 public:
  /// Default maximum time allowed for a TLS handshake to complete.
  static constexpr std::chrono::seconds kHandshakeTimeout{10};

  /**
   * @brief Loads TLS files from the environment and binds on the IPv4 wildcard.
   *
   * The server certificate and key are read from KEUNLAS_LOCALHOST_CRT and
   * KEUNLAS_LOCALHOST_KEY. KEUNLAS_CA is loaded as the client trust store and
   * clients must present a certificate signed by that CA.
   *
   * @param base_loop Event loop that owns the acceptor.
   * @param port TCP port to listen on.
   * @param n_threads Number of worker threads created by start().
   * @param handshake_timeout Maximum time allowed for a TLS handshake.
   * @throws std::runtime_error If a variable is missing or setup fails.
   */
  server(eventloop* base_loop, uint16_t port, int n_threads = 0,
         std::chrono::steady_clock::duration handshake_timeout =
             kHandshakeTimeout);

  /// Stops accepting and releases the server resources.
  ~server() override;

  /// @copydoc kuap::net::server_base::start
  void start() override;

  /// @copydoc kuap::net::server_base::stop
  void stop() override;

  /// @copydoc kuap::net::server_base::set_on_connection
  void set_on_connection(connection_cb cb) override;

  /// @copydoc kuap::net::server_base::set_on_stream
  void set_on_stream(stream_cb cb) override;

  /// @copydoc kuap::net::server_base::set_on_highwater
  void set_on_highwater(std::size_t highwater_mark, highwater_cb cb) override;

  /// @copydoc kuap::net::server_base::set_on_input_limit
  void set_on_input_limit(std::size_t input_limit,
                          input_limit_cb callback) override;

  /// @copydoc kuap::net::server_base::set_on_write_complete
  void set_on_write_complete(write_complete_cb cb) override;

 private:
  /// Arms an asynchronous accept on the base loop.
  void arm_accept();

  /// Starts TLS handshake and creates connection after success.
  void start_handshake(eventloop* loop, std::shared_ptr<transport> transport);

  /// Applies callbacks and starts a newly handshaken connection.
  void on_connection_accepted(const connection_ptr& conn);

  /// Handles closure of a connection created by this server.
  void on_connection_close(const connection_ptr& conn);

 private:
  /// Event loop that owns the acceptor.
  eventloop* base_loop_;
  /// Worker loops used by accepted connections.
  eventloop_threadpool loop_pool_;
  /// TLS 1.3 context shared with accepted transports.
  std::shared_ptr<asio::ssl::context> context_;
  /// Asynchronous TCP acceptor.
  asio::ip::tcp::acceptor acceptor_;
  /// Cancellation signal for the pending accept.
  asio::cancellation_signal cancel_sig_{};
  /// Whether start() has already run.
  bool started_{false};
  /// Whether accepting new connections is allowed.
  std::atomic<bool> accepting_{false};

  /// State-change callback copied to new connections.
  connection_cb on_connection_{};
  /// Complete-stream callback copied to new connections.
  stream_cb on_stream_{};
  /// Configured output high-water mark.
  std::size_t highwater_mark_{connection::kHighWaterSize};
  /// High-water callback copied to new connections.
  highwater_cb on_highwater_{};
  /// Configured input storage limit.
  std::size_t input_limit_{connection::kInputLimit};
  /// Input-limit callback copied to new connections.
  input_limit_cb on_input_limit_{};
  /// Write-complete callback copied to new connections.
  write_complete_cb on_write_complete_{};

  /// Maximum duration allowed for each TLS handshake.
  std::chrono::steady_clock::duration handshake_timeout_;
  /// Protects active connection tracking.
  std::mutex connections_mutex_;
  /// Active connections accepted by this server.
  std::unordered_set<connection_ptr> connections_;
};

}  // namespace kuap::net::tls

#endif  // !KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_TLS_SERVER_H_
