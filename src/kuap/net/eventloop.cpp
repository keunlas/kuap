#include <kuap/net/eventloop.h>

#include <utility>

namespace kuap::net {

eventloop::eventloop()
    : io_ctx_(), work_guard_(asio::make_work_guard(io_ctx_)) {}

asio::io_context& eventloop::io_ctx() { return io_ctx_; }

void eventloop::run() {
  try {
    io_ctx_.run();
  } catch (const std::exception& e) {
    const std::string emsg{"your callbacks has threw a exception: "};
    throw std::runtime_error(emsg + e.what());
  }
}

void eventloop::post(std::function<void()> cb) {
  asio::post(io_ctx_, std::move(cb));
}

void eventloop::graceful_quit() { work_guard_.reset(); }

void eventloop::stop() { io_ctx_.stop(); }

void eventloop::restart() { io_ctx_.restart(); }

eventloop_thread::eventloop_thread() {
  thread_ = std::thread([this] { loop_.run(); });
}

eventloop_thread::~eventloop_thread() { stop(); }

eventloop* eventloop_thread::loop() { return &loop_; }

void eventloop_thread::stop() {
  if (thread_.joinable()) {
    loop_.graceful_quit();
    thread_.join();
  }
}

eventloop_threadpool::eventloop_threadpool(eventloop* base_loop, int n_threads)
    : base_loop_(base_loop), n_threads_(n_threads) {}

eventloop_threadpool::~eventloop_threadpool() { stop(); }

int& eventloop_threadpool::n_threads() noexcept { return n_threads_; }

const int& eventloop_threadpool::n_threads() const noexcept {
  return n_threads_;
}

void eventloop_threadpool::start() {
  for (int i = 0; i < n_threads_; ++i) {
    auto t = std::make_unique<eventloop_thread>();
    loops_.push_back(t->loop());
    threads_.push_back(std::move(t));
  }
}

void eventloop_threadpool::stop() {
  for (auto& t : threads_) t->stop();
  threads_.clear();
  loops_.clear();
}

eventloop* eventloop_threadpool::next_loop() {
  if (threads_.empty()) return base_loop_;
  eventloop* loop = loops_[next_loop_idx_];
  next_loop_idx_ = (next_loop_idx_ + 1) % loops_.size();
  return loop;
}

}  // namespace kuap::net
