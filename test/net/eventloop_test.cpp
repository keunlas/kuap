#include <kuap/net/eventloop.h>

#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <future>
#include <vector>

namespace {

using kuap::net::eventloop;
using kuap::net::eventloop_thread;
using kuap::net::eventloop_threadpool;

void executes_posted_callbacks_in_order() {
  eventloop loop;
  std::vector<int> order;

  loop.post([&] { order.push_back(1); });
  loop.post([&] { order.push_back(2); });
  loop.post([&] { order.push_back(3); });
  loop.graceful_quit();
  loop.run();

  assert(order == (std::vector<int>{1, 2, 3}));
}

void graceful_quit_drains_existing_tasks() {
  eventloop loop;
  std::vector<int> order;

  loop.post([&] {
    order.push_back(1);
    loop.graceful_quit();
  });
  loop.post([&] { order.push_back(2); });
  loop.post([&] { order.push_back(3); });
  loop.run();

  assert(order == (std::vector<int>{1, 2, 3}));
}

void stop_returns_immediately_and_restart_resumes_queued_tasks() {
  eventloop loop;
  std::vector<int> order;

  loop.post([&] { order.push_back(1); });
  loop.post([&] { order.push_back(2); });
  loop.stop();
  loop.run();

  assert(order.empty());

  loop.restart();
  loop.graceful_quit();
  loop.run();

  assert(order == (std::vector<int>{1, 2}));
}

void eventloop_thread_runs_posted_work_and_stops() {
  eventloop_thread worker;
  std::promise<int> completed;
  auto future = completed.get_future();
  int observed = 0;

  worker.loop()->post([&] {
    observed = 42;
    completed.set_value(observed);
  });

  const auto status = future.wait_for(std::chrono::seconds(2));
  assert(status == std::future_status::ready);
  const int completed_value = future.get();
  assert(completed_value == 42);
  assert(observed == 42);

  worker.stop();
  worker.stop();
}

void threadpool_reports_and_updates_worker_count() {
  eventloop base;
  eventloop_threadpool pool(&base, 0);

  assert(pool.n_threads() == 0);
  pool.n_threads() = 2;
  assert(pool.n_threads() == 2);

  const auto& const_pool = pool;
  assert(const_pool.n_threads() == 2);
}

void threadpool_uses_base_loop_without_workers() {
  eventloop base;
  eventloop_threadpool pool(&base, 0);
  eventloop* selected = nullptr;

  base.post([&] {
    selected = pool.next_loop();
    base.graceful_quit();
  });
  base.run();

  assert(selected == &base);
}

void threadpool_round_robins_across_running_workers() {
  eventloop base;
  eventloop_threadpool pool(&base, 3);
  pool.start();

  std::array<eventloop*, 3> assigned{};
  std::atomic<int> completed{0};
  std::promise<void> all_completed;
  auto completed_future = all_completed.get_future();

  base.post([&] {
    for (std::size_t i = 0; i < assigned.size(); ++i) {
      assigned[i] = pool.next_loop();
    }
    assert(assigned[0] != &base);
    assert(assigned[1] != &base);
    assert(assigned[2] != &base);
    assert(assigned[0] != assigned[1]);
    assert(assigned[1] != assigned[2]);
    assert(assigned[2] != assigned[0]);
    eventloop* repeated = pool.next_loop();
    assert(repeated == assigned[0]);

    for (auto* worker : assigned) {
      worker->post([&] {
        if (completed.fetch_add(1) + 1 == 3) {
          all_completed.set_value();
        }
      });
    }
    base.graceful_quit();
  });
  base.run();

  const auto status = completed_future.wait_for(std::chrono::seconds(2));
  assert(status == std::future_status::ready);
  assert(completed.load() == 3);

  pool.stop();
  base.restart();
  eventloop* after_stop = nullptr;
  base.post([&] {
    after_stop = pool.next_loop();
    base.graceful_quit();
  });
  base.run();

  assert(after_stop == &base);
}

}  // namespace

int main() {
  executes_posted_callbacks_in_order();
  graceful_quit_drains_existing_tasks();
  stop_returns_immediately_and_restart_resumes_queued_tasks();
  eventloop_thread_runs_posted_work_and_stops();
  threadpool_reports_and_updates_worker_count();
  threadpool_uses_base_loop_without_workers();
  threadpool_round_robins_across_running_workers();
}
