#ifndef KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_EVENTLOOP_H_
#define KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_EVENTLOOP_H_

#include <asio.hpp>
#include <cstddef>
#include <functional>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

namespace kuap::net {

/**
 * @brief Single-threaded Asio event loop.
 *
 * Owns an asio::io_context and keeps it alive with a work guard until
 * graceful_quit() or stop() is called.
 */
class eventloop {
  /// Work guard that keeps the I/O context running.
  using workguard =
      decltype(asio::make_work_guard(std::declval<asio::io_context&>()));

 public:
  /// Constructs an event loop with its work guard enabled.
  eventloop();

  eventloop(const eventloop&) = delete;
  eventloop& operator=(const eventloop&) = delete;

  /// Returns the underlying Asio I/O context.
  asio::io_context& io_ctx();

  /// Runs on the calling thread until stopped or no work remains.
  void run();

  /// Schedules a callback to run on this event loop.
  void post(std::function<void()> cb);

  /// Allows the loop to exit after outstanding work completes.
  void graceful_quit();

  /// Stops the event loop immediately.
  void stop();

  /// Prepares the I/O context to run again after stop().
  void restart();

 private:
  /// Owned Asio I/O context.
  asio::io_context io_ctx_;
  /// Work guard that keeps io_ctx_.run() active.
  workguard work_guard_;
};

/// Event loop bound to a dedicated worker thread.
class eventloop_thread {
 public:
  /// Constructs a worker and starts running its event loop.
  eventloop_thread();

  /// Stops the event loop and joins the worker thread.
  ~eventloop_thread();

  eventloop_thread(const eventloop_thread&) = delete;
  eventloop_thread& operator=(const eventloop_thread&) = delete;

  /// Returns the loop executed by this worker.
  eventloop* loop();

  /**
   * @brief Stops the event loop and joins the worker thread.
   *
   * Outstanding Asio operations must be cancelled or completed first, or the
   * join may block.
   */
  void stop();

 private:
  /// Event loop owned by this worker.
  eventloop loop_;
  /// Thread executing loop_.
  std::thread thread_;
};

/// Pool of worker event loops used to distribute connections.
class eventloop_threadpool {
 public:
  /// Constructs a pool attached to base_loop with n_threads workers.
  explicit eventloop_threadpool(eventloop* base_loop, int n_threads = 0);

  /// Stops all worker threads.
  ~eventloop_threadpool();

  /// Returns a mutable reference to the configured worker count.
  int& n_threads() noexcept;

  /// Returns the configured worker count.
  const int& n_threads() const noexcept;

  /// Creates and runs the configured number of worker threads.
  void start();

  /// Stops and removes all worker threads.
  void stop();

  /**
   * @brief Returns the next worker loop in round-robin order.
   *
   * Must be called only from base_loop_. Returns base_loop_ when no workers
   * are running.
   */
  eventloop* next_loop();

 private:
  /// Event loop used when no workers are configured.
  eventloop* base_loop_;
  /// Number of worker threads to create.
  int n_threads_;
  /// Owned worker threads.
  std::vector<std::unique_ptr<eventloop_thread>> threads_;
  /// Event loops exposed by the worker threads.
  std::vector<eventloop*> loops_;
  /// Index of the next loop returned by next_loop().
  std::size_t next_loop_idx_{0};
};

}  // namespace kuap::net

#endif  // !KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_EVENTLOOP_H_
