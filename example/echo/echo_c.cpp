// Echo 客户端示例：从标准输入读取行作为一个流发送，并打印服务端回显。
//
// 构建：
//   cmake --preset debug
//   cmake --build --preset debug --target echo_s echo_c
//
// 先启动 echo_s：
//   ./build/debug/example/echo/echo_s
//
// 再运行客户端：
//   printf 'hello\nworld\n' | ./build/debug/example/echo/echo_c

#include <kuap/kuap.h>

#include <iostream>
#include <memory>
#include <string>

int main() {
  std::string data;
  for (std::string line; std::getline(std::cin, line);) {
    data += line;
    data += '\n';
  }

  kuap::stream request{1};
  request.append_header("content-length", std::to_string(data.size()));
  request.append_header("content-type", "plain/text");

  const std::string header_body = request.headers_stream();
  kuap::frame::header header_frame{};
  header_frame.body_len = header_body.size();
  header_frame.type = KUAP_TYPE_HEADER;
  header_frame.stream_id = request.id();

  kuap::frame::header data_frame{};
  data_frame.body_len = data.size();
  data_frame.type = KUAP_TYPE_DATA;
  data_frame.flags = KUAP_FLAG_END_STREAM;
  data_frame.stream_id = request.id();

  kuap::net::eventloop loop{};
  asio::ip::tcp::socket socket(loop.io_ctx());
  asio::error_code ec;
  socket.connect(
      asio::ip::tcp::endpoint(asio::ip::make_address_v4("127.0.0.1"), 8080),
      ec);
  if (ec) {
    std::cerr << "connect failed: " << ec.message() << '\n';
    return 1;
  }

  auto conn = std::make_shared<kuap::net::connection>(&loop, std::move(socket));
  conn->set_on_connection([&](const kuap::net::connection_ptr& c) {
    if (!c->is_connected()) return;
    c->send(header_frame.to_nstream());
    c->send(header_body);
    c->send(data_frame.to_nstream());
    c->send(data);
  });
  conn->set_on_stream([&](const kuap::net::connection_ptr& c,
                          kuap::stream* stream, kuap::net::timepoint) {
    std::cout << stream->body();
    c->shutdown();
    loop.graceful_quit();
  });

  conn->start();
  loop.run();
  return 0;
}
