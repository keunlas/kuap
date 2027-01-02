// Echo 服务端示例。
//
// 构建：
//   cmake --preset debug
//   cmake --build --preset debug --target echo_s echo_c
//
// 启动服务（Ctrl+C 退出）：
//   ./build/debug/example/echo/echo_s
//
// 另开终端运行客户端：
//   printf 'hello\nworld\n' | ./build/debug/example/echo/echo_c

#include <kuap/kuap.h>

#include <csignal>
#include <format>
#include <iostream>
#include <latch>
#include <thread>

class echo_server {
 public:
  echo_server(kuap::net::eventloop* base_loop, uint16_t port, int n_threads = 0)
      : loop_(base_loop), s_(base_loop, port, n_threads) {
    s_.set_on_connection(
        std::bind(&echo_server::on_connection, this, std::placeholders::_1));
    s_.set_on_stream(std::bind(&echo_server::on_stream, this,
                               std::placeholders::_1, std::placeholders::_2,
                               std::placeholders::_3));
  }

  void start() { s_.start(); }

  void stop() { s_.stop(); }

 private:
  void on_connection(const kuap::net::connection_ptr& conn) {
    loop_->post([conn]() {
      if (conn->is_connected()) {
        std::cout << std::format("{:>21} | start\n", conn->peer_addr());
      } else {
        std::cout << std::format("{:>21} | end\n", conn->peer_addr());
      }
    });
  }

  void on_stream(const kuap::net::connection_ptr& conn, kuap::stream* stream,
                 kuap::net::timepoint) {
    {
      // HEADER
      std::string resp_header{"status: 200\r\n"};
      kuap::frame::header fhdr{};
      fhdr.body_len = resp_header.size();
      fhdr.type = KUAP_TYPE_HEADER;
      fhdr.stream_id = stream->id();
      conn->send(fhdr.to_nstream());
      conn->send(std::move(resp_header));
    }
    {
      // DATA
      std::string resp_data{stream->headers_stream() + "\r\n" + stream->body()};
      kuap::frame::header fhdr{};
      fhdr.body_len = resp_data.size();
      fhdr.type = KUAP_TYPE_DATA;
      fhdr.flags = KUAP_FLAG_END_STREAM;
      fhdr.stream_id = stream->id();
      conn->send(fhdr.to_nstream());
      conn->send(std::move(resp_data));
    }

    loop_->post([conn = conn->peer_addr(), id = stream->id()]() {
      std::cout << std::format("{:>21} | stream id {}\n", conn, id);
    });
  }

 private:
  kuap::net::eventloop* loop_;
  kuap::net::server s_;
};

int main() {
  kuap::net::eventloop loop{};
  echo_server svr(&loop, 8080, 2);
  svr.start();

  std::latch exit_latch{1};
  asio::signal_set signals(loop.io_ctx(), SIGINT, SIGTERM);
  signals.async_wait([&](const std::error_code& ec, int) {
    if (ec) return;
    svr.stop();
    loop.graceful_quit();
  });

  std::thread loop_thread([&] {
    loop.run();
    exit_latch.count_down();
  });

  exit_latch.wait();
  loop_thread.join();
  return 0;
}
