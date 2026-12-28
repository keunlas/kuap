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
 * Each eventloop owns an asio::io_context and a work guard that keeps the loop
 * alive until graceful_quit() or stop() is called. One eventloop is intended
 * to run on one thread.
 */
class eventloop {
  /// Type of the work guard that keeps the I/O context running.
  using workguard =
      decltype(asio::make_work_guard(std::declval<asio::io_context&>()));

 public:
  /**
   * @brief Constructs an event loop with its work guard enabled.
   */
  eventloop();

  eventloop(const eventloop&) = delete;
  eventloop& operator=(const eventloop&) = delete;

  /**
   * @brief Returns the underlying Asio I/O context.
   *
   * @return Reference to the owned I/O context.
   */
  asio::io_context& io_ctx();

  /**
   * @brief Runs the event loop on the calling thread.
   *
   * Blocks until there is no more work, the work guard is reset, or stop() is
   * called.
   */
  void run();

  /**
   * @brief Schedules a callback to run on this event loop.
   *
   * @param cb Callback to execute asynchronously.
   */
  void post(std::function<void()> cb);

  /**
   * @brief Allows the loop to exit after outstanding work completes.
   */
  void graceful_quit();

  /**
   * @brief Stops the event loop immediately.
   */
  void stop();

  /**
   * @brief Prepares the I/O context to be run again after stop().
   */
  void restart();

 private:
  /// Asio I/O context owned by this loop.
  asio::io_context io_ctx_;
  /// Work guard that keeps io_ctx_.run() active.
  workguard work_guard_;
};

/**
 * @brief Event loop bound to a dedicated worker thread.
 */
class eventloop_thread {
 public:
  /**
   * @brief Constructs a worker and starts running its event loop.
   */
  eventloop_thread();

  /**
   * @brief Stops and joins the worker thread.
   */
  ~eventloop_thread();

  eventloop_thread(const eventloop_thread&) = delete;
  eventloop_thread& operator=(const eventloop_thread&) = delete;

  /**
   * @brief Returns the event loop executed by this worker.
   *
   * @return Pointer to the worker event loop.
   */
  eventloop* loop();

  /**
   * @brief Stops the event loop and joins the worker thread.
   *
   * @note All outstanding Asio operations must be cancelled or completed before
   *       calling stop(), otherwise join() may block indefinitely.
   */
  void stop();

 private:
  /// Event loop owned by this worker.
  eventloop loop_;
  /// Thread executing loop_.
  std::thread thread_;
};

/**
 * @brief Pool of worker event loops used to distribute connections.
 */
class eventloop_threadpool {
 public:
  /**
   * @brief Constructs a worker pool attached to a base event loop.
   *
   * @param base_loop Base event loop used when the pool has no workers.
   * @param n_threads Number of worker threads to create in start().
   */
  explicit eventloop_threadpool(eventloop* base_loop, int n_threads = 0);

  /**
   * @brief Stops all worker threads.
   */
  ~eventloop_threadpool();

  /**
   * @brief Returns the configured worker thread count.
   *
   * @return Mutable reference to the worker thread count.
   */
  int& n_threads() noexcept;

  /**
   * @brief Returns the configured worker thread count.
   *
   * @return Constant reference to the worker thread count.
   */
  const int& n_threads() const noexcept;

  /**
   * @brief Creates and runs the configured number of worker threads.
   */
  void start();

  /**
   * @brief Stops and removes all worker threads.
   */
  void stop();

  /**
   * @brief Selects the next worker event loop using round-robin order.
   *
   * @note This method must be called only from base_loop_.
   * @return The next worker loop, or base_loop_ when the pool has no workers.
   */
  eventloop* next_loop();

 private:
  /// Event loop used when no worker threads are configured.
  eventloop* base_loop_;
  /// Number of worker threads to create.
  int n_threads_;
  /// Owned worker threads.
  std::vector<std::unique_ptr<eventloop_thread>> threads_;
  /// Event loops exposed by the worker threads.
  std::vector<eventloop*> loops_;
  /// Index of the next worker loop returned by next_loop().
  std::size_t next_loop_idx_{0};
};

}  // namespace kuap::net

#endif  // !KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_EVENTLOOP_H_
