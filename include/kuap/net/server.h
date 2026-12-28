#ifndef KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_SERVER_H_
#define KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_SERVER_H_

#include <kuap/net/connection.h>
#include <kuap/net/eventloop.h>

#include <asio.hpp>
#include <cstddef>
#include <cstdint>

namespace kuap::net {

/**
 * @brief TCP server that accepts KUAP connections and dispatches them to worker
 *        event loops.
 *
 * The acceptor runs on the supplied base event loop. Accepted sockets are
 * assigned round-robin to worker loops when the server owns worker threads, or
 * to the base event loop otherwise.
 */
class server {
 public:
  /**
   * @brief Constructs and binds a TCP server.
   *
   * Opens, binds, and starts listening on the IPv4 wildcard address at the
   * requested port with address reuse enabled.
   *
   * @param base_loop Event loop that owns the acceptor.
   * @param port TCP port to listen on.
   * @param n_threads Number of worker threads to create in start().
   * @throws std::runtime_error if the acceptor cannot be opened, configured,
   *         bound, or put into listening mode.
   */
  server(eventloop* base_loop, uint16_t port, int n_threads = 0);

  /**
   * @brief Stops the server and releases its acceptor.
   */
  ~server();

  /**
   * @brief Starts the worker thread pool and begins accepting connections.
   *
   * Calling start() more than once has no effect.
   */
  void start();

  /**
   * @brief Cancels accepting, closes the acceptor, and stops worker threads.
   */
  void stop();

  /**
   * @brief Sets the callback installed on newly accepted connections.
   *
   * @param cb Callback invoked when a connection becomes active.
   */
  void set_on_connection(connection_cb cb);

  /**
   * @brief Sets the stream callback installed on newly accepted connections.
   *
   * @param cb Callback invoked when a complete stream is received.
   */
  void set_on_stream(stream_cb cb);

  /**
   * @brief Sets the high-water mark and callback installed on newly accepted
   *        connections.
   *
   * @param highwater_mark Queued output size in bytes that triggers the
   *                       high-water callback.
   * @param cb Callback invoked when queued output crosses the high-water mark.
   */
  void set_on_highwater(std::size_t highwater_mark, highwater_cb cb);

  /**
   * @brief Sets the write-complete callback installed on newly accepted
   *        connections.
   *
   * @param cb Callback invoked when all queued output has been written.
   */
  void set_on_write_complete(write_complete_cb cb);

 private:
  /**
   * @brief Arms the next asynchronous accept operation on base_loop_.
   */
  void arm_accept();

 private:
  /// Event loop that owns the acceptor.
  eventloop* base_loop_;
  /// Pool of event loops for accepted connections.
  eventloop_threadpool loop_pool_;
  /// Asynchronous TCP acceptor.
  asio::ip::tcp::acceptor acceptor_;
  /// Cancellation signal used to stop pending accept operations.
  asio::cancellation_signal cancel_sig_{};
  /// Whether start() has been called.
  bool started_{false};

  /// Output high-water mark installed on accepted connections.
  std::size_t highwater_mark_{connection::kHighWaterSize};
  /// High-water callback installed on accepted connections.
  highwater_cb on_highwater_{};

  /// Callback installed on accepted connections.
  connection_cb on_connection_{};
  /// Stream callback installed on accepted connections.
  stream_cb on_stream_{};

  /// Write-complete callback installed on accepted connections.
  write_complete_cb on_write_complete_{};
};

}  // namespace kuap::net

#endif  // !KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_SERVER_H_
