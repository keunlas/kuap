#ifndef KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_CONNECTION_H_
#define KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_CONNECTION_H_

#include <kuap/buffer.h>
#include <kuap/frame.h>
#include <kuap/net/eventloop.h>
#include <kuap/net/transport.h>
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

/// Returns the current steady-clock time point.
timepoint now();

/// Callback invoked on activation and close; check is_connected() for state.
using connection_cb = std::function<void(const connection_ptr&)>;

/**
 * @brief Callback invoked when queued output crosses a water mark.
 *
 * Invoked when queued output exceeds the high-water mark and, while reads are
 * paused, when it drops to or below half of that mark. Receives the current
 * queued byte count. The default pauses reads above the mark and resumes them
 * at or below half of it.
 */
using highwater_cb = std::function<void(const connection_ptr&, std::size_t)>;

/**
 * @brief Callback invoked when input storage reaches or would exceed its limit.
 *
 * Receives the connection and its current input byte occupancy. The connection
 * closes after the callback returns.
 */
using input_limit_cb = std::function<void(const connection_ptr&, std::size_t)>;

/// Callback invoked when a connection closes.
using close_cb = std::function<void(const connection_ptr&)>;

/// Callback invoked when all queued output has been written to the socket.
using write_complete_cb = std::function<void(const connection_ptr&)>;

/**
 * @brief Callback invoked when a received stream is complete.
 *
 * The stream pointer is owned by the connection and valid only during the
 * callback.
 */
using stream_cb =
    std::function<void(const connection_ptr&, stream*, timepoint)>;

/**
 * @brief Asynchronous TCP connection that reassembles KUAP streams.
 *
 * Reads KUAP frames, reassembles HEADER and DATA frames by stream ID, and
 * emits completed streams. It must be owned by a std::shared_ptr because
 * asynchronous operations retain a shared_from_this() reference.
 * If a callback throws while the connection is active, the connection is
 * closed before the exception propagates.
 */
class connection : public std::enable_shared_from_this<connection> {
 public:
  /// Default idle time in minutes after which a pending read is cancelled.
  static constexpr std::size_t kReadTimeout = 10UL;
  /// Default time in seconds after which a pending shutdown is aborted.
  static constexpr std::size_t kShutdownTimeout = 10UL;
  /// Number of writable bytes reserved for each socket read.
  static constexpr std::size_t kInputBufferSize = 65536UL;
  /// Default queued output size above which the high-water callback fires.
  static constexpr std::size_t kHighWaterSize = 64UL * 1024UL * 1024UL;
  /// Default maximum input storage size in bytes.
  static constexpr std::size_t kInputLimit = 64UL * 1024UL * 1024UL;

 public:
  /// Constructs a connection bound to loop and takes ownership of socket.
  connection(eventloop* loop, asio::ip::tcp::socket socket);

  /// Constructs a connection bound to loop and takes ownership of transport.
  connection(eventloop* loop, std::shared_ptr<transport_base> transport);

  /// Destroys the connection and marks it disconnected.
  ~connection();

  /// Returns "address:port", or an empty string if unavailable.
  const std::string& peer_addr() const;

  /// Returns the owning event loop.
  eventloop* loop() const;

  /// Returns true while the connection is active.
  bool is_connected() const;

  /// Returns true when queued output exceeds highwater_mark().
  bool is_highwater() const noexcept;

  /// Returns a mutable reference to the high-water mark in bytes.
  std::size_t& highwater_mark() noexcept;

  /// Returns the high-water mark in bytes.
  const std::size_t& highwater_mark() const noexcept;

  /// Returns true once input storage has reached or exceeded its limit.
  bool is_input_limit() const noexcept;

  /// Returns a mutable reference to the input storage limit in bytes.
  std::size_t& input_limit() noexcept;

  /// Returns the input storage limit in bytes.
  const std::size_t& input_limit() const noexcept;

  /// Mutable read idle timeout; affects only subsequently armed reads.
  std::chrono::steady_clock::duration& read_timeout() noexcept;

  /// Returns the read idle timeout.
  const std::chrono::steady_clock::duration& read_timeout() const noexcept;

  /// Mutable shutdown timeout; affects only subsequently started shutdowns.
  std::chrono::steady_clock::duration& shutdown_timeout() noexcept;

  /// Returns the shutdown timeout.
  const std::chrono::steady_clock::duration& shutdown_timeout() const noexcept;

  /// Sets the callback invoked on activation and close cleanup.
  void set_on_connection(connection_cb cb);

  /// Sets the callback invoked for each complete stream.
  void set_on_stream(stream_cb cb);

  /// Sets the callback invoked when the connection closes.
  void set_on_close(close_cb cb);

  /// Sets the output high-water mark and callback.
  void set_on_highwater(std::size_t highwater_mark, highwater_cb cb);

  /// Sets the input storage limit and limit callback.
  void set_on_input_limit(std::size_t input_limit, input_limit_cb callback);

  /// Sets the callback invoked when all queued output is written.
  void set_on_write_complete(write_complete_cb cb);

  /// Posts activation to the loop; no-op if active or closed.
  void start();

  /// Queues bytes for asynchronous sending.
  void send(std::string msg);

  /**
   * @brief Half-closes the send direction after queued output drains.
   *
   * New sends are rejected while receiving continues until peer EOF or the
   * read timeout. Repeated calls have no effect.
   */
  void shutdown();

  /**
   * @brief Forces the connection to close on its event loop.
   *
   * Cancels pending I/O, closes the socket, discards queued output and
   * unfinished streams, and invokes final callbacks.
   */
  void force_close();

  /// Requests a read pause; any in-flight read completes with its timeout.
  void pause_read();

  /// Resumes reading; no-op while reading, after EOF, or after close.
  void resume_read();

 private:
  /// Direction of an asynchronous socket operation.
  enum class io_direction { read, write };
  /// Connection lifecycle state.
  enum class conn_state { idle, active, closed };
  /// Read operation and pause state.
  enum class read_state { idle, reading, paused, reading_paused, eof };
  /// Send operation and shutdown state.
  enum class write_state {
    idle,
    writing,
    shutdown_pending,
    writing_shutdown_pending,
    shutting_down,
    shutdown,
  };

  /// Input stream plus the storage amounts charged to it.
  struct stream_entry {
    explicit stream_entry(std::uint32_t stream_id) : value(stream_id) {}

    /// Reassembled incoming stream.
    kuap::stream value;
    /// Accumulated DATA and HEADER body bytes in streams_total_bytes_.
    std::size_t bytes{0};
  };

  /// Arms an asynchronous read when allowed.
  void arm_read();

  /// Parses all complete frames currently buffered in input_.
  void parse_frame();

  /// Handles control frames and stream frame reassembly.
  void parse_stream(const frame::header& fhdr, std::string_view payload);

  /// Enqueues a message and starts writing if needed.
  void arm_write(std::string msg);

  /// Writes all queued output asynchronously.
  void handle_write();

  /// Removes transferred bytes from the front of the output queue.
  void consume_output(std::size_t bytes);

  /// Shuts down the send direction once shutdown is pending and output drains.
  void shutdown_write();

  /// Handles an asynchronous I/O error or read timeout.
  void handle_error(io_direction direction, const std::error_code& ec,
                    std::size_t bytes_transferred, bool read_timed_out = false);

  /// Handles peer EOF and drains queued output.
  void handle_close();

  /// Finalizes after peer EOF once output is empty.
  void maybe_finish_close();

  /// Forces close on the event loop.
  void force_close_on_loop();

  /// Invokes the input-limit callback once and then closes the connection.
  void trigger_input_limit();

  /// Performs one-time cleanup and invokes final callbacks.
  void finalize_connection();

 private:
  /// Event loop that executes all socket operations.
  eventloop* loop_;
  /// Peer address captured at construction.
  std::string peer_addr_;
  /// Transport that owns the socket.
  std::shared_ptr<transport_base> transport_;

  /// Current connection lifecycle state.
  conn_state state_{conn_state::idle};
  /// Current read operation and pause state.
  read_state rstate_{read_state::idle};
  /// Current send operation and shutdown state.
  write_state wstate_{write_state::idle};

  /// Idle time after which a pending read is cancelled.
  std::chrono::steady_clock::duration read_timeout_;
  /// Timer that cancels reads exceeding read_timeout_.
  asio::steady_timer read_timeout_timer_;
  /// Generation of the current read used to reject stale timeouts.
  std::uint64_t read_generation_{0};
  /// Input buffer for incoming frames.
  buffer input_{kInputBufferSize};
  /// Partially assembled streams keyed by stream ID.
  std::map<uint32_t, stream_entry> streams_{};
  /// Parsed DATA and HEADER body bytes retained in streams_.
  std::size_t streams_total_bytes_{0};
  /// Maximum input storage allowed for the connection.
  std::size_t input_limit_{kInputLimit};
  /// Whether the input limit has triggered.
  bool input_limit_triggered_{false};

  /// Time after which a pending shutdown is aborted.
  std::chrono::steady_clock::duration shutdown_timeout_;
  /// Timer that aborts shutdown exceeding shutdown_timeout_.
  asio::steady_timer shutdown_timeout_timer_;
  /// Output chunks; shared ownership keeps in-flight data alive.
  std::deque<std::shared_ptr<std::string>> out_queue_{};
  /// Total number of bytes currently queued for output.
  std::size_t out_bytes_{0};

  /// Callback invoked when the connection changes active state.
  connection_cb on_connection_{};
  /// Callback invoked when a complete stream is received.
  stream_cb on_stream_{};
  /// Callback invoked when the connection closes.
  close_cb on_close_{};
  /// Queued output threshold in bytes for high-water handling.
  std::size_t highwater_mark_;
  /// Callback invoked when queued output crosses a water mark.
  highwater_cb on_highwater_;
  /// Callback invoked when all queued output has been written.
  write_complete_cb on_write_complete_{};
  /// Callback invoked when input storage reaches or exceeds its limit.
  input_limit_cb on_input_limit_{};
};

}  // namespace kuap::net

#endif  // !KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_CONNECTION_H_
