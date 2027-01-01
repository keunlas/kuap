#ifndef KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_SERVER_H_
#define KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_SERVER_H_

#include <kuap/net/connection.h>
#include <kuap/net/eventloop.h>

#include <asio.hpp>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace kuap::net {

/**
 * @brief TCP server that accepts KUAP connections on worker event loops.
 *
 * The acceptor runs on base_loop. Accepted sockets are assigned round-robin to
 * worker loops, or to base_loop when no worker threads are configured.
 */
class server {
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
  ~server();

  /// Starts worker threads and accepting; repeated calls have no effect.
  void start();

  /// Cancels accepting, closes the acceptor, and stops worker threads.
  void stop();

  /// Sets the state-change callback for newly accepted connections.
  void set_on_connection(connection_cb cb);

  /// Sets the complete-stream callback for newly accepted connections.
  void set_on_stream(stream_cb cb);

  /// Sets the high-water mark and callback for newly accepted connections.
  void set_on_highwater(std::size_t highwater_mark, highwater_cb cb);

  /// Sets the input storage limit and callback for newly accepted connections.
  void set_on_input_limit(std::size_t input_limit, input_limit_cb callback);

  /// Sets the write-complete callback for newly accepted connections.
  void set_on_write_complete(write_complete_cb cb);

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
};

}  // namespace kuap::net

#endif  // !KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_SERVER_H_
