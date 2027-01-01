#ifndef KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_SERVER_H_
#define KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_SERVER_H_

#include <kuap/net/connection.h>
#include <kuap/net/eventloop.h>

#include <asio.hpp>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <unordered_set>

namespace kuap::net {

/// Abstract server interface shared by plain and TLS servers.
class server_base {
 public:
  /// Allows concrete servers to be destroyed through the base pointer.
  virtual ~server_base() = default;

  /// Starts accepting connections; repeated calls have no effect.
  virtual void start() = 0;

  /// Stops accepting and releases server resources.
  virtual void stop() = 0;

  /// Sets the connection-state callback for new connections.
  virtual void set_on_connection(connection_cb cb) = 0;

  /// Sets the complete-stream callback for new connections.
  virtual void set_on_stream(stream_cb cb) = 0;

  /// Sets the output high-water mark and callback for new connections.
  virtual void set_on_highwater(std::size_t highwater_mark,
                                highwater_cb cb) = 0;

  /// Sets the input storage limit and callback for new connections.
  virtual void set_on_input_limit(std::size_t input_limit,
                                  input_limit_cb callback) = 0;

  /// Sets the write-complete callback for new connections.
  virtual void set_on_write_complete(write_complete_cb cb) = 0;
};

/**
 * @brief TCP server that accepts KUAP connections on worker event loops.
 *
 * The acceptor runs on base_loop. Accepted sockets are assigned round-robin to
 * worker loops, or to base_loop when no worker threads are configured.
 */
class server final : public server_base {
 public:
  /**
   * @brief Binds and listens on the IPv4 wildcard address.
   *
   * @param base_loop Event loop that owns the acceptor.
   * @param port TCP port to listen on.
   * @param n_threads Number of worker threads to create in start().
   * @throws std::runtime_error If the acceptor cannot be opened, configured,
   *         bound, or put into listening mode.
   */
  server(eventloop* base_loop, uint16_t port, int n_threads = 0);

  /// Stops the server and releases its acceptor.
  ~server() override;

  /// @copydoc server_base::start
  void start() override;

  /// @copydoc server_base::stop
  void stop() override;

  /// @copydoc server_base::set_on_connection
  void set_on_connection(connection_cb cb) override;

  /// @copydoc server_base::set_on_stream
  void set_on_stream(stream_cb cb) override;

  /// @copydoc server_base::set_on_highwater
  void set_on_highwater(std::size_t highwater_mark, highwater_cb cb) override;

  /// @copydoc server_base::set_on_input_limit
  void set_on_input_limit(std::size_t input_limit,
                          input_limit_cb callback) override;

  /// @copydoc server_base::set_on_write_complete
  void set_on_write_complete(write_complete_cb cb) override;

 private:
  /// Arms an asynchronous accept operation.
  void arm_accept();

  /// Tasks to be handled when a connection is accepted.
  void on_connection_accepted(const connection_ptr& conn);

  /// Tasks to be handled when a connection is closed.
  void on_connection_close(const connection_ptr& conn);

 private:
  /// Event loop that owns the acceptor.
  eventloop* base_loop_;
  /// Pool of event loops for accepted connections.
  eventloop_threadpool loop_pool_;
  /// Asynchronous TCP acceptor.
  asio::ip::tcp::acceptor acceptor_;
  /// Cancellation signal for pending accepts.
  asio::cancellation_signal cancel_sig_{};
  /// Whether start() has been called.
  bool started_{false};
  /// Whether accepting is still allowed.
  std::atomic<bool> accepting_{false};

  /// State-change callback for accepted connections.
  connection_cb on_connection_{};
  /// Stream callback for accepted connections.
  stream_cb on_stream_{};
  /// Output high-water mark for accepted connections.
  std::size_t highwater_mark_{connection::kHighWaterSize};
  /// High-water callback for accepted connections.
  highwater_cb on_highwater_{};
  /// Input storage limit for accepted connections.
  std::size_t input_limit_{connection::kInputLimit};
  /// Input-limit callback for accepted connections.
  input_limit_cb on_input_limit_{};
  /// Write-complete callback for accepted connections.
  write_complete_cb on_write_complete_{};

  /// Protects active connection tracking.
  std::mutex connections_mutex_;
  /// Active connections accepted by this server.
  std::unordered_set<connection_ptr> connections_;
};

}  // namespace kuap::net

#endif  // !KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_SERVER_H_
