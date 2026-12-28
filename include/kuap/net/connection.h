#ifndef KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_CONNECTION_H_
#define KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_CONNECTION_H_

#include <kuap/buffer.h>
#include <kuap/frame.h>
#include <kuap/net/eventloop.h>
#include <kuap/stream.h>

#include <asio.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>

namespace kuap::net {

class connection;

/// Shared pointer that keeps a connection alive during asynchronous work.
using connection_ptr = std::shared_ptr<connection>;

/// Steady-clock time point attached to stream callbacks.
using timepoint = std::chrono::steady_clock::time_point;

/**
 * @brief Returns the current steady-clock time point.
 *
 * @return Current time point.
 */
timepoint now();

/// Callback invoked when a connection becomes active.
using connection_cb = std::function<void(const connection_ptr&)>;

/**
 * @brief Callback invoked when the queued output crosses the high-water mark.
 *
 * The second argument is the current number of bytes queued for output. The
 * default callback pauses reads when the mark is exceeded and resumes them
 * once queued output falls below it.
 */
using highwater_cb = std::function<void(const connection_ptr&, std::size_t)>;

/// Callback invoked when a connection closes.
using close_cb = std::function<void(const connection_ptr&)>;

/// Callback invoked when all queued output has been written to the socket.
using write_complete_cb = std::function<void(const connection_ptr&)>;

/**
 * @brief Callback invoked when a received stream is complete.
 *
 * The stream pointer is owned by the connection and remains valid only for the
 * duration of the callback.
 */
using stream_cb =
    std::function<void(const connection_ptr&, stream*, timepoint)>;

/**
 * @brief Asynchronous TCP connection that parses KUAP frames into streams.
 *
 * A connection reads KUAP frame headers and payloads, reassembles HEADER and
 * DATA frames by stream ID, and emits completed streams through its callback.
 * It must be owned by a std::shared_ptr because asynchronous operations keep
 * the connection alive through shared_from_this().
 */
class connection : public std::enable_shared_from_this<connection> {
 public:
  /// Default idle time in minutes after which a pending read is cancelled.
  static constexpr std::size_t kReadTimeout = 10UL;
  /// Number of writable bytes reserved for each socket read.
  static constexpr std::size_t kInputBufferSize = 65536UL;
  /// Default queued output size above which the high-water callback fires.
  static constexpr std::size_t kHighWaterSize = 64UL * 1024UL * 1024UL;

 public:
  /**
   * @brief Constructs a connection bound to an event loop.
   *
   * The remote endpoint address is captured when it is available from the
   * supplied socket.
   *
   * @param loop Event loop that owns all socket operations.
   * @param socket Connected TCP socket to manage.
   */
  connection(eventloop* loop, asio::ip::tcp::socket socket);

  /**
   * @brief Destroys the connection and marks it disconnected.
   */
  ~connection();

  /**
   * @brief Returns the peer address in "address:port" form.
   *
   * @return Peer address string, or an empty string if the remote endpoint
   *         could not be obtained.
   */
  const std::string& peer_addr() const;

  /**
   * @brief Returns the event loop associated with the connection.
   *
   * @return Pointer to the owning event loop.
   */
  eventloop* loop() const;

  /**
   * @brief Reports whether the connection is active.
   *
   * @return true after start() activates the connection and before it closes.
   */
  bool is_connected() const;

  /**
   * @brief Reports whether queued output exceeds the high-water mark.
   *
   * @return true when the queued output size is greater than
   *         highwater_mark().
   */
  bool is_highwater() const noexcept;

  /**
   * @brief Returns a mutable reference to the queued-output high-water mark.
   *
   * Changing the mark affects subsequent high-water checks; it does not itself
   * pause or resume reads.
   *
   * @return Mutable reference to the high-water mark in bytes.
   */
  std::size_t& highwater_mark() noexcept;

  /**
   * @brief Returns the queued-output high-water mark.
   *
   * @return Constant reference to the high-water mark in bytes.
   */
  const std::size_t& highwater_mark() const noexcept;

  /**
   * @brief Returns a mutable reference to the read idle timeout.
   *
   * The timeout applies to subsequently armed reads; changing it does not
   * affect a read that is already pending.
   *
   * @return Mutable reference to the read idle timeout.
   */
  std::chrono::steady_clock::duration& read_timeout() noexcept;

  /**
   * @brief Returns the read idle timeout.
   *
   * @return Constant reference to the read idle timeout.
   */
  const std::chrono::steady_clock::duration& read_timeout() const noexcept;

  /**
   * @brief Sets the callback invoked when the connection becomes active.
   *
   * @param cb Callback to invoke from the connection event loop.
   */
  void set_on_connection(connection_cb cb);

  /**
   * @brief Sets the callback invoked when a complete stream is received.
   *
   * @param cb Callback to invoke from the connection event loop.
   */
  void set_on_stream(stream_cb cb);

  /**
   * @brief Sets the callback invoked when the connection closes.
   *
   * @param cb Callback to invoke from the connection event loop.
   */
  void set_on_close(close_cb cb);

  /**
   * @brief Sets the output high-water mark and its callback.
   *
   * @param highwater_mark Queued output size in bytes that triggers the
   *                       high-water callback.
   * @param cb Callback to invoke from the connection event loop when queued
   *           output crosses the high-water mark.
   */
  void set_on_highwater(std::size_t highwater_mark, highwater_cb cb);

  /**
   * @brief Sets the callback invoked when all queued output is written.
   *
   * @param cb Callback to invoke from the connection event loop after the
   *           output queue becomes empty.
   */
  void set_on_write_complete(write_complete_cb cb);

  /**
   * @brief Starts reading KUAP frames asynchronously.
   *
   * Posts activation to the connection's event loop. If the connection is
   * already active or has reached EOF, this call has no effect.
   */
  void start();

  /**
   * @brief Queues bytes to be written to the socket.
   *
   * @param msg Bytes to send.
   */
  void send(std::string msg);

  /**
   * @brief Initiates a TCP half-close on the send direction.
   *
   * New sends are rejected while queued output continues to drain. Once the
   * output queue is empty and no write is outstanding, the socket's send
   * direction is shut down. Receiving continues until the peer closes the
   * connection or the read timeout expires. Calling this method more than once
   * has no effect.
   */
  void shutdown();

  /**
   * @brief Forces the connection to close.
   *
   * Posts to the connection event loop, cancels pending reads and writes,
   * closes the socket, discards queued output and unfinished streams, and
   * invokes the connection callbacks.
   */
  void force_close();

  /**
   * @brief Pauses reading from the socket.
   *
   * Posts the pause to the connection event loop. An in-flight read may still
   * complete, but no further read is armed until resume_read() is called.
   */
  void pause_read();

  /**
   * @brief Resumes reading from the socket.
   *
   * Posts the resume to the connection event loop and arms a read if the
   * connection is still active.
   */
  void resume_read();

 private:
  /// Direction of an asynchronous socket operation.
  enum class io_direction { read, write };

  /**
   * @brief Arms an asynchronous socket read when the connection can accept one.
   */
  void arm_read();

  /**
   * @brief Parses all complete KUAP frames currently buffered in input_.
   */
  void parse_frame();

  /**
   * @brief Applies a frame to its stream and emits the stream on END_STREAM.
   *
   * @param fhdr Parsed frame header.
   * @param payload Frame body bytes.
   */
  void parse_stream(const frame::header& fhdr, std::string_view payload);

  /**
   * @brief Appends a message to the output queue and starts writing if needed.
   *
   * @param msg Bytes to enqueue.
   */
  void arm_write(std::string msg);

  /**
   * @brief Starts an asynchronous write for all queued output buffers.
   */
  void handle_write();

  /**
   * @brief Handles an I/O error reported by an asynchronous socket operation.
   *
   * @param direction Direction that produced the completion.
   * @param ec Error reported by Asio.
   * @param bytes_transferred Bytes transferred by the completed operation.
   * @param read_timed_out Whether the read was cancelled by its timeout.
   */
  void handle_error(io_direction direction, const std::error_code& ec,
                    std::size_t bytes_transferred,
                    bool read_timed_out = false);

  /**
   * @brief Shuts down the socket's send direction when queued output drains.
   */
  void shutdown_write();

  /**
   * @brief Handles normal connection termination.
   */
  void handle_close();

  /**
   * @brief Handles a locally initiated forced close on the event loop.
   */
  void force_close_on_loop();

  /**
   * @brief Performs one-shot cleanup and invokes the connection callbacks.
   */
  void finalize_connection();

  /**
   * @brief Removes transferred bytes from the front of the output queue.
   *
   * @param bytes Number of bytes successfully written.
   */
  void consume_output(std::size_t bytes);

 private:
  /// Event loop that executes all socket operations.
  eventloop* loop_;
  /// Peer address captured when the connection is constructed.
  std::string peer_addr_;
  /// Asynchronous TCP socket.
  asio::ip::tcp::socket socket_;
  /// Whether the connection has been activated and not yet closed.
  bool connected_{false};

  /// Timer used to cancel reads that exceed read_timeout_.
  asio::steady_timer read_timedout_timer_;
  /// Idle time after which a pending read is cancelled.
  std::chrono::steady_clock::duration read_timeout_;
  /// Cancellation signal passed to pending read operations.
  asio::cancellation_signal read_cancel_sig_{};
  /// Generation of the current read used to reject stale timeout completions.
  std::uint64_t read_generation_{0};

  /// Whether an asynchronous read is currently outstanding.
  bool reading_{false};
  /// Whether the peer has reached EOF on the receive side.
  bool eof_{false};
  /// Whether reads are currently paused.
  bool read_paused_{false};
  /// Input buffer used to assemble incoming frames.
  buffer input_{kInputBufferSize};
  /// Partially assembled streams keyed by stream ID.
  std::map<uint32_t, kuap::stream> streams_{};

  /// Whether an asynchronous write is currently outstanding.
  bool writing_{false};
  /// Whether the send direction has been shut down and rejects new sends.
  bool write_shutdown_requested_{false};
  /// Whether the TCP send direction has been shut down.
  bool write_shutdown_done_{false};
  /// Output chunks waiting to be written. Shared ownership keeps in-flight
  /// buffers alive if final cleanup clears the queue before completion.
  std::deque<std::shared_ptr<std::string>> out_queue_{};
  /// Total number of bytes currently queued for output.
  std::size_t out_bytes_{0};

  /// Queued output size in bytes above which the high-water callback fires.
  std::size_t highwater_mark_;
  /// Callback invoked when queued output crosses the high-water mark.
  highwater_cb on_highwater_;

  /// Callback invoked when the connection becomes active.
  connection_cb on_connection_{};
  /// Callback invoked when a complete stream is received.
  stream_cb on_stream_{};
  /// Callback invoked when the connection closes.
  close_cb on_close_{};

  /// Callback invoked when all queued output has been written.
  write_complete_cb on_write_complete_{};
};

}  // namespace kuap::net

#endif  // !KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_CONNECTION_H_
