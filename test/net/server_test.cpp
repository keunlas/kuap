#include <kuap/frame.h>
#include <kuap/net/server.h>

#include <asio.hpp>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {

using kuap::net::connection_ptr;
using kuap::net::eventloop;
using kuap::net::eventloop_thread;

std::uint16_t allocate_ephemeral_port() {
  asio::io_context io_ctx;
  asio::ip::tcp::acceptor acceptor(
      io_ctx, asio::ip::tcp::endpoint(asio::ip::tcp::v4(), 0));
  const std::uint16_t port = acceptor.local_endpoint().port();
  acceptor.close();
  return port;
}

struct test_server {
  std::uint16_t port{};
  std::unique_ptr<kuap::net::server> server;
};

test_server make_server(eventloop* loop, int n_threads) {
  for (int attempt = 0; attempt < 10; ++attempt) {
    const std::uint16_t port = allocate_ephemeral_port();
    try {
      auto instance =
          std::make_unique<kuap::net::server>(loop, port, n_threads);
      return test_server{port, std::move(instance)};
    } catch (const std::runtime_error&) {
    }
  }
  throw std::runtime_error("unable to bind a test server port");
}

std::string encode_frame(std::uint32_t stream_id, std::uint8_t type,
                         std::uint8_t flags, std::string_view body = {}) {
  const kuap::frame::header header{static_cast<std::uint32_t>(body.size()),
                                   type, flags, stream_id};
  std::string encoded = header.to_nstream();
  encoded.append(body);
  return encoded;
}

asio::ip::tcp::socket connect_client(asio::io_context& io_ctx,
                                     std::uint16_t port) {
  asio::ip::tcp::socket socket(io_ctx);
  socket.connect(
      asio::ip::tcp::endpoint(asio::ip::make_address_v4("127.0.0.1"), port));
  return socket;
}

void stop_server(kuap::net::server& server, eventloop* loop) {
  std::promise<void> stopped;
  auto stopped_future = stopped.get_future();
  loop->post([&] {
    server.stop();
    stopped.set_value();
  });
  const auto status = stopped_future.wait_for(std::chrono::seconds(2));
  assert(status == std::future_status::ready);
}

void accepts_connections_and_stops_active_clients() {
  eventloop_thread server_loop;
  std::promise<eventloop*> active_loop;
  auto active_loop_future = active_loop.get_future();
  std::promise<std::pair<std::string, std::string>> received_stream;
  auto received_future = received_stream.get_future();
  std::promise<void> closed;
  auto closed_future = closed.get_future();
  std::atomic<int> active_calls{0};

  auto server = make_server(server_loop.loop(), 0);
  server.server->set_on_connection([&](const connection_ptr& conn) {
    if (conn->is_connected()) {
      if (active_calls.fetch_add(1) == 0) {
        active_loop.set_value(conn->loop());
      }
    } else {
      closed.set_value();
    }
  });
  server.server->set_on_stream(
      [&](const connection_ptr&, kuap::stream* value, auto) {
        received_stream.set_value({value->headers_stream(), value->body()});
      });
  server.server->start();
  server.server->start();

  asio::io_context client_io;
  auto client = connect_client(client_io, server.port);
  const std::string frames =
      encode_frame(7, KUAP_TYPE_HEADER, 0, "x-test: server\r\n") +
      encode_frame(7, KUAP_TYPE_DATA, KUAP_FLAG_END_STREAM, "body");
  asio::write(client, asio::buffer(frames));

  const auto active_status =
      active_loop_future.wait_for(std::chrono::seconds(2));
  assert(active_status == std::future_status::ready);
  const eventloop* connection_loop = active_loop_future.get();
  assert(connection_loop == server_loop.loop());
  const auto received_status =
      received_future.wait_for(std::chrono::seconds(2));
  assert(received_status == std::future_status::ready);
  const auto received = received_future.get();
  assert(received.first == "x-test: server\r\n");
  assert(received.second == "body");
  assert(active_calls.load() == 1);

  stop_server(*server.server, server_loop.loop());
  const auto closed_status = closed_future.wait_for(std::chrono::seconds(2));
  assert(closed_status == std::future_status::ready);
  client.close();
}

void propagates_callbacks_and_connection_limits() {
  eventloop_thread server_loop;
  std::promise<void> activated;
  auto activated_future = activated.get_future();
  std::promise<std::size_t> highwater;
  auto highwater_future = highwater.get_future();
  std::promise<void> write_complete;
  auto write_complete_future = write_complete.get_future();
  std::promise<std::size_t> input_limit_hit;
  auto input_limit_future = input_limit_hit.get_future();
  std::size_t observed_highwater_mark = 0;
  std::size_t observed_input_limit = 0;

  auto server = make_server(server_loop.loop(), 0);
  server.server->set_on_connection([&](const connection_ptr& conn) {
    if (!conn->is_connected()) return;
    observed_highwater_mark = conn->highwater_mark();
    observed_input_limit = conn->input_limit();
    activated.set_value();
    conn->send("hello");
  });
  server.server->set_on_highwater(
      2, [&](const connection_ptr&, std::size_t waterline) {
        highwater.set_value(waterline);
      });
  server.server->set_on_write_complete(
      [&](const connection_ptr&) { write_complete.set_value(); });
  server.server->set_on_input_limit(
      1024, [&](const connection_ptr&, std::size_t occupancy) {
        input_limit_hit.set_value(occupancy);
      });
  server.server->start();

  asio::io_context client_io;
  auto client = connect_client(client_io, server.port);

  const auto activated_status =
      activated_future.wait_for(std::chrono::seconds(2));
  assert(activated_status == std::future_status::ready);
  assert(observed_highwater_mark == 2);
  assert(observed_input_limit == 1024);
  const auto highwater_status =
      highwater_future.wait_for(std::chrono::seconds(2));
  assert(highwater_status == std::future_status::ready);
  const std::size_t waterline = highwater_future.get();
  assert(waterline == 5);
  const auto write_complete_status =
      write_complete_future.wait_for(std::chrono::seconds(2));
  assert(write_complete_status == std::future_status::ready);

  const std::string oversized(1025, 'x');
  asio::write(client, asio::buffer(oversized));

  const auto input_limit_status =
      input_limit_future.wait_for(std::chrono::seconds(2));
  assert(input_limit_status == std::future_status::ready);
  const std::size_t occupancy = input_limit_future.get();
  assert(occupancy >= 1024);

  stop_server(*server.server, server_loop.loop());
  client.close();
}

void distributes_connections_across_worker_loops() {
  eventloop_thread server_loop;
  std::mutex mutex;
  int accepted = 0;
  eventloop* worker_loops[2]{nullptr, nullptr};
  std::promise<void> both_accepted;
  auto both_accepted_future = both_accepted.get_future();

  auto server = make_server(server_loop.loop(), 2);
  server.server->set_on_connection([&](const connection_ptr& conn) {
    if (!conn->is_connected()) return;
    std::lock_guard<std::mutex> lock(mutex);
    if (accepted < 2) {
      worker_loops[accepted] = conn->loop();
    }
    ++accepted;
    if (accepted == 2) {
      both_accepted.set_value();
    }
  });
  server.server->start();

  asio::io_context client_io;
  auto first = connect_client(client_io, server.port);
  auto second = connect_client(client_io, server.port);

  const auto accepted_status =
      both_accepted_future.wait_for(std::chrono::seconds(2));
  assert(accepted_status == std::future_status::ready);
  assert(worker_loops[0] != nullptr);
  assert(worker_loops[1] != nullptr);
  assert(worker_loops[0] != server_loop.loop());
  assert(worker_loops[1] != server_loop.loop());
  assert(worker_loops[0] != worker_loops[1]);

  first.close();
  second.close();
  stop_server(*server.server, server_loop.loop());
}

void rejects_port_already_in_use() {
  eventloop loop;
  asio::ip::tcp::acceptor occupied(
      loop.io_ctx(), asio::ip::tcp::endpoint(asio::ip::tcp::v4(), 0));
  const std::uint16_t port = occupied.local_endpoint().port();
  bool threw = false;

  try {
    kuap::net::server candidate(&loop, port);
  } catch (const std::runtime_error&) {
    threw = true;
  }

  assert(threw);
}

}  // namespace

int main() {
  accepts_connections_and_stops_active_clients();
  propagates_callbacks_and_connection_limits();
  distributes_connections_across_worker_loops();
  rejects_port_already_in_use();
}
