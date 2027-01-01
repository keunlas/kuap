#include <kuap/frame.h>
#include <kuap/net/tls/server.h>
#include <openssl/ssl.h>

#include <array>
#include <asio.hpp>
#include <asio/ssl.hpp>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <future>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace {

using kuap::net::connection_ptr;
using kuap::net::eventloop;
using kuap::net::eventloop_thread;

std::string required_env(const char* name) {
  const char* value = std::getenv(name);
  assert(value != nullptr);
  assert(value[0] != '\0');
  return value;
}

std::uint16_t allocate_ephemeral_port() {
  asio::io_context io_ctx;
  asio::ip::tcp::acceptor acceptor(
      io_ctx, asio::ip::tcp::endpoint(asio::ip::tcp::v4(), 0));
  const std::uint16_t port = acceptor.local_endpoint().port();
  acceptor.close();
  return port;
}

struct test_tls_server {
  std::uint16_t port{};
  std::unique_ptr<kuap::net::tls::server> server;
};

test_tls_server make_tls_server(
    eventloop* loop, int n_threads,
    std::chrono::steady_clock::duration handshake_timeout =
        kuap::net::tls::server::kHandshakeTimeout) {
  for (int attempt = 0; attempt < 10; ++attempt) {
    const std::uint16_t port = allocate_ephemeral_port();
    try {
      auto instance = std::make_unique<kuap::net::tls::server>(
          loop, port, n_threads, handshake_timeout);
      return test_tls_server{port, std::move(instance)};
    } catch (const std::runtime_error&) {
    }
  }
  throw std::runtime_error("unable to bind a test TLS server port");
}

void configure_client_context(asio::ssl::context& context,
                              bool include_client_certificate) {
  const int min_version_result =
      SSL_CTX_set_min_proto_version(context.native_handle(), TLS1_3_VERSION);
  const int max_version_result =
      SSL_CTX_set_max_proto_version(context.native_handle(), TLS1_3_VERSION);
  assert(min_version_result == 1);
  assert(max_version_result == 1);
  context.load_verify_file(required_env("KEUNLAS_CA"));
  context.set_verify_mode(asio::ssl::verify_peer);
  context.set_verify_callback(asio::ssl::host_name_verification("localhost"));

  if (include_client_certificate) {
    context.use_certificate_chain_file(required_env("KEUNLAS_CLIENT_CRT"));
    context.use_private_key_file(required_env("KEUNLAS_CLIENT_KEY"),
                                 asio::ssl::context::pem);
  }
}

std::string encode_frame(std::uint32_t stream_id, std::uint8_t type,
                         std::uint8_t flags, std::string_view body = {}) {
  const kuap::frame::header header{static_cast<std::uint32_t>(body.size()),
                                   type, flags, stream_id};
  std::string encoded = header.to_nstream();
  encoded.append(body);
  return encoded;
}

void stop_server(kuap::net::tls::server& server, eventloop* loop) {
  std::promise<void> stopped;
  auto stopped_future = stopped.get_future();
  loop->post([&] {
    server.stop();
    stopped.set_value();
  });
  const auto status = stopped_future.wait_for(std::chrono::seconds(2));
  assert(status == std::future_status::ready);
}

void performs_mutual_tls_1_3_handshake_and_exchanges_stream() {
  eventloop_thread server_loop;
  std::promise<std::pair<std::string, std::string>> received_stream;
  auto received_future = received_stream.get_future();
  std::promise<void> server_closed;
  auto server_closed_future = server_closed.get_future();

  auto server = make_tls_server(server_loop.loop(), 0);
  server.server->set_on_connection([&](const connection_ptr& conn) {
    if (!conn->is_connected()) {
      server_closed.set_value();
    }
  });
  server.server->set_on_stream(
      [&](const connection_ptr&, kuap::stream* value, auto) {
        received_stream.set_value(
            std::make_pair(value->headers_stream(), value->body()));
      });
  server.server->start();

  asio::io_context io_ctx;
  asio::ssl::context ssl_context(asio::ssl::context::tls_client);
  configure_client_context(ssl_context, true);
  asio::ssl::stream<asio::ip::tcp::socket> stream(io_ctx, ssl_context);
  asio::steady_timer deadline(io_ctx);
  bool timed_out = false;
  bool completed = false;
  std::error_code connect_error;
  std::error_code handshake_error;
  std::error_code write_error;
  std::error_code read_error;
  std::error_code shutdown_error;
  bool verified = false;
  std::string negotiated_version;
  std::string write_payload;
  std::array<unsigned char, KUAP_FRAME_HEADER_LENGTH> pong_bytes{};
  std::size_t bytes_read = 0;

  auto finish = [&] {
    if (completed) return;
    completed = true;
    deadline.cancel();
    io_ctx.stop();
  };

  deadline.expires_after(std::chrono::seconds(3));
  deadline.async_wait([&](const std::error_code& ec) {
    if (!ec && !completed) {
      timed_out = true;
      completed = true;
      io_ctx.stop();
    }
  });

  stream.next_layer().async_connect(
      asio::ip::tcp::endpoint(asio::ip::make_address_v4("127.0.0.1"),
                              server.port),
      [&](const std::error_code& ec) {
        connect_error = ec;
        if (ec) {
          finish();
          return;
        }
        stream.async_handshake(
            asio::ssl::stream_base::client,
            [&](const std::error_code& handshake_ec) {
              handshake_error = handshake_ec;
              if (handshake_ec) {
                finish();
                return;
              }
              const char* version = SSL_get_version(stream.native_handle());
              assert(version != nullptr);
              negotiated_version = version;
              verified =
                  SSL_get_verify_result(stream.native_handle()) == X509_V_OK;

              write_payload =
                  encode_frame(42, KUAP_TYPE_HEADER, 0, "x-test: tls\r\n") +
                  encode_frame(42, KUAP_TYPE_DATA, KUAP_FLAG_END_STREAM,
                               "hello") +
                  encode_frame(42, KUAP_TYPE_PING, KUAP_FLAG_ACK);
              asio::async_write(
                  stream, asio::buffer(write_payload),
                  [&](const std::error_code& write_ec, std::size_t) {
                    write_error = write_ec;
                    if (write_ec) {
                      finish();
                      return;
                    }
                    asio::async_read(
                        stream, asio::buffer(pong_bytes),
                        [&](const std::error_code& read_ec, std::size_t n) {
                          read_error = read_ec;
                          bytes_read = n;
                          if (read_ec) {
                            finish();
                            return;
                          }
                          stream.async_shutdown(
                              [&](const std::error_code& shutdown_ec) {
                                shutdown_error = shutdown_ec;
                                finish();
                              });
                        });
                  });
            });
      });

  io_ctx.run();

  assert(!timed_out);
  assert(!connect_error);
  assert(!handshake_error);
  assert(!write_error);
  assert(!read_error);
  assert(!shutdown_error);
  assert(verified);
  assert(negotiated_version == "TLSv1.3");
  assert(bytes_read == KUAP_FRAME_HEADER_LENGTH);
  const std::string expected_pong = encode_frame(42, KUAP_TYPE_PONG, 0);
  assert(std::memcmp(pong_bytes.data(), expected_pong.data(),
                     expected_pong.size()) == 0);

  const auto received_status =
      received_future.wait_for(std::chrono::seconds(2));
  assert(received_status == std::future_status::ready);
  const auto received = received_future.get();
  assert(received.first == "x-test: tls\r\n");
  assert(received.second == "hello");
  const auto closed_status =
      server_closed_future.wait_for(std::chrono::seconds(2));
  assert(closed_status == std::future_status::ready);

  stop_server(*server.server, server_loop.loop());
}

void rejects_client_without_certificate() {
  eventloop_thread server_loop;
  std::atomic<bool> server_connection_started{false};

  auto server = make_tls_server(server_loop.loop(), 0);
  server.server->set_on_connection(
      [&](const connection_ptr&) { server_connection_started.store(true); });
  server.server->start();

  asio::io_context io_ctx;
  asio::ssl::context ssl_context(asio::ssl::context::tls_client);
  configure_client_context(ssl_context, false);
  asio::ssl::stream<asio::ip::tcp::socket> stream(io_ctx, ssl_context);
  asio::steady_timer deadline(io_ctx);
  bool timed_out = false;
  bool completed = false;
  bool read_attempted = false;
  std::error_code connect_error;
  std::error_code handshake_error;
  std::error_code read_error;
  std::string ping_payload;
  std::array<unsigned char, KUAP_FRAME_HEADER_LENGTH> response{};
  std::size_t response_bytes = 0;

  auto finish = [&] {
    if (completed) return;
    completed = true;
    deadline.cancel();
    io_ctx.stop();
  };

  deadline.expires_after(std::chrono::seconds(3));
  deadline.async_wait([&](const std::error_code& ec) {
    if (!ec && !completed) {
      timed_out = true;
      completed = true;
      io_ctx.stop();
    }
  });

  ping_payload = encode_frame(1, KUAP_TYPE_PING, KUAP_FLAG_ACK);
  stream.next_layer().async_connect(
      asio::ip::tcp::endpoint(asio::ip::make_address_v4("127.0.0.1"),
                              server.port),
      [&](const std::error_code& ec) {
        connect_error = ec;
        if (ec) {
          finish();
          return;
        }
        stream.async_handshake(
            asio::ssl::stream_base::client,
            [&](const std::error_code& handshake_ec) {
              handshake_error = handshake_ec;
              if (handshake_ec) {
                finish();
                return;
              }
              read_attempted = true;
              asio::async_write(
                  stream, asio::buffer(ping_payload),
                  [&](const std::error_code& write_ec, std::size_t) {
                    if (write_ec) {
                      read_error = write_ec;
                      finish();
                      return;
                    }
                    asio::async_read(
                        stream, asio::buffer(response),
                        [&](const std::error_code& read_ec, std::size_t n) {
                          read_error = read_ec;
                          response_bytes = n;
                          finish();
                        });
                  });
            });
      });

  io_ctx.run();

  assert(!timed_out);
  assert(!connect_error);
  if (!handshake_error) {
    assert(read_attempted);
    assert(read_error || response_bytes < KUAP_FRAME_HEADER_LENGTH);
  }
  assert(!server_connection_started.load());

  stop_server(*server.server, server_loop.loop());
}

void times_out_incomplete_tls_handshake() {
  eventloop_thread server_loop;
  std::atomic<bool> server_connection_started{false};

  auto server =
      make_tls_server(server_loop.loop(), 0, std::chrono::milliseconds(500));
  server.server->set_on_connection(
      [&](const connection_ptr&) { server_connection_started.store(true); });
  server.server->start();

  asio::io_context io_ctx;
  asio::ip::tcp::socket socket(io_ctx);
  socket.connect(asio::ip::tcp::endpoint(asio::ip::make_address_v4("127.0.0.1"),
                                         server.port));
  std::array<unsigned char, 16> buffer{};
  bool read_finished = false;
  std::error_code read_error;
  std::size_t bytes_read = 0;

  socket.async_read_some(asio::buffer(buffer),
                         [&](const std::error_code& ec, std::size_t n) {
                           read_finished = true;
                           read_error = ec;
                           bytes_read = n;
                         });

  io_ctx.run_for(std::chrono::milliseconds(50));
  assert(!read_finished);

  io_ctx.restart();
  io_ctx.run_for(std::chrono::seconds(2));
  assert(read_finished);
  assert(read_error);
  assert(bytes_read == 0);
  assert(!server_connection_started.load());

  stop_server(*server.server, server_loop.loop());
}

void completes_close_notify_shutdown() {
  eventloop_thread server_loop;
  std::promise<void> server_active;
  auto server_active_future = server_active.get_future();
  std::promise<void> server_closed;
  auto server_closed_future = server_closed.get_future();

  auto server = make_tls_server(server_loop.loop(), 0);
  server.server->set_on_connection([&](const connection_ptr& conn) {
    if (conn->is_connected()) {
      server_active.set_value();
    } else {
      server_closed.set_value();
    }
  });
  server.server->start();

  asio::io_context io_ctx;
  asio::ssl::context ssl_context(asio::ssl::context::tls_client);
  configure_client_context(ssl_context, true);
  asio::ssl::stream<asio::ip::tcp::socket> stream(io_ctx, ssl_context);
  asio::steady_timer deadline(io_ctx);
  bool timed_out = false;
  bool completed = false;
  std::error_code connect_error;
  std::error_code handshake_error;
  std::error_code shutdown_error;

  auto finish = [&] {
    if (completed) return;
    completed = true;
    deadline.cancel();
    io_ctx.stop();
  };

  deadline.expires_after(std::chrono::seconds(3));
  deadline.async_wait([&](const std::error_code& ec) {
    if (!ec && !completed) {
      timed_out = true;
      completed = true;
      io_ctx.stop();
    }
  });

  stream.next_layer().async_connect(
      asio::ip::tcp::endpoint(asio::ip::make_address_v4("127.0.0.1"),
                              server.port),
      [&](const std::error_code& ec) {
        connect_error = ec;
        if (ec) {
          finish();
          return;
        }
        stream.async_handshake(
            asio::ssl::stream_base::client,
            [&](const std::error_code& handshake_ec) {
              handshake_error = handshake_ec;
              if (handshake_ec) {
                finish();
                return;
              }
              stream.async_shutdown([&](const std::error_code& shutdown_ec) {
                shutdown_error = shutdown_ec;
                finish();
              });
            });
      });

  io_ctx.run();

  assert(!timed_out);
  assert(!connect_error);
  assert(!handshake_error);
  assert(!shutdown_error);
  const auto active_status =
      server_active_future.wait_for(std::chrono::seconds(2));
  assert(active_status == std::future_status::ready);
  const auto closed_status =
      server_closed_future.wait_for(std::chrono::seconds(2));
  assert(closed_status == std::future_status::ready);

  stop_server(*server.server, server_loop.loop());
}

}  // namespace

int main() {
  performs_mutual_tls_1_3_handshake_and_exchanges_stream();
  rejects_client_without_certificate();
  times_out_incomplete_tls_handshake();
  completes_close_notify_shutdown();
}
