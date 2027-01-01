#include <kuap/frame.h>
#include <kuap/net/connection.h>

#include <asio.hpp>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "../helper/fake_transport.h"

namespace {

using kuap::net::connection;
using kuap::net::eventloop;
using kuap::net::timepoint;
using kuap::test::fake_transport;

struct captured_stream {
  std::uint32_t id{};
  std::string headers{};
  std::string body{};
};

std::string encode_frame(std::uint32_t stream_id, std::uint8_t type,
                         std::uint8_t flags, std::string_view body = {}) {
  const kuap::frame::header header{static_cast<std::uint32_t>(body.size()),
                                   type, flags, stream_id};
  std::string encoded = header.to_nstream();
  encoded.append(body);
  return encoded;
}

std::string encode_data(std::uint32_t stream_id, std::uint8_t flags,
                        std::string_view body = {}) {
  return encode_frame(stream_id, KUAP_TYPE_DATA, flags, body);
}

std::string encode_headers(std::uint32_t stream_id, std::uint8_t flags,
                           std::string_view body) {
  return encode_frame(stream_id, KUAP_TYPE_HEADER, flags, body);
}

captured_stream capture_stream(kuap::stream* value) {
  return captured_stream{value->id(), value->headers_stream(), value->body()};
}

class connection_fixture {
 public:
  explicit connection_fixture(std::string peer_addr = "127.0.0.1:12345")
      : transport_(std::make_shared<fake_transport>(loop_.io_ctx(),
                                                    std::move(peer_addr))),
        conn_(std::make_shared<connection>(&loop_, transport_)) {}

  ~connection_fixture() {
    conn_->set_on_connection({});
    conn_->set_on_stream({});
    conn_->set_on_close({});
    conn_->set_on_highwater(connection::kHighWaterSize, {});
    conn_->set_on_input_limit(connection::kInputLimit, {});
    conn_->set_on_write_complete({});
    conn_->force_close();
    loop_.io_ctx().poll();
    conn_.reset();
    transport_.reset();
  }

  void start() {
    conn_->start();
    loop_.io_ctx().poll();
    assert(conn_->is_connected());
    assert(transport_->has_pending_read());
  }

  eventloop loop_;
  std::shared_ptr<fake_transport> transport_;
  std::shared_ptr<connection> conn_;
};

void triggers_activation_and_close_callbacks_once() {
  connection_fixture fixture;
  std::vector<bool> connection_states;
  std::size_t close_calls = 0;

  fixture.conn_->set_on_connection([&](const auto& conn) {
    connection_states.push_back(conn->is_connected());
  });
  fixture.conn_->set_on_close([&](const auto&) { ++close_calls; });

  assert(!fixture.conn_->is_connected());
  fixture.start();
  assert(connection_states.size() == 1);
  assert(connection_states[0]);
  assert(close_calls == 0);

  fixture.conn_->start();
  fixture.loop_.io_ctx().poll();
  assert(connection_states.size() == 1);

  fixture.conn_->force_close();
  fixture.loop_.io_ctx().poll();

  assert(!fixture.conn_->is_connected());
  assert(connection_states.size() == 2);
  assert(!connection_states[1]);
  assert(close_calls == 1);
  assert(fixture.transport_->close_calls() >= 1);

  fixture.conn_->force_close();
  fixture.loop_.io_ctx().poll();
  assert(close_calls == 1);
}

void parses_frame_split_across_reads() {
  connection_fixture fixture;
  const std::string frame = encode_data(1, KUAP_FLAG_END_STREAM, "hello");
  std::vector<captured_stream> emitted;
  timepoint callback_time{};

  fixture.conn_->set_on_stream(
      [&](const auto&, kuap::stream* value, timepoint timestamp) {
        emitted.push_back(capture_stream(value));
        callback_time = timestamp;
      });
  fixture.start();

  const timepoint before = kuap::net::now();
  for (std::size_t i = 0; i < frame.size(); ++i) {
    fixture.transport_->deliver(std::string_view(frame).substr(i, 1));
    if (i + 1 < frame.size()) {
      assert(emitted.empty());
    }
    assert(fixture.transport_->has_pending_read());
  }
  const timepoint after = kuap::net::now();

  assert(emitted.size() == 1);
  assert(emitted[0].id == 1);
  assert(emitted[0].headers.empty());
  assert(emitted[0].body == "hello");
  assert(callback_time >= before);
  assert(callback_time <= after);
}

void reassembles_coalesced_interleaved_streams() {
  connection_fixture fixture;
  std::string coalesced;
  coalesced += encode_headers(1, 0, "a: one\r\n");
  coalesced += encode_headers(2, 0, "b: two\r\n");
  coalesced += encode_data(1, 0, "hello ");
  coalesced += encode_data(3, KUAP_FLAG_END_STREAM, "solo");
  coalesced += encode_headers(2, 0, "B: upper\r\n");
  coalesced += encode_data(2, 0, "world ");
  coalesced += encode_headers(1, 0, "c: three\r\n");
  coalesced += encode_data(1, KUAP_FLAG_END_STREAM, "one");
  coalesced += encode_data(2, KUAP_FLAG_END_STREAM, "two");
  std::vector<captured_stream> emitted;

  fixture.conn_->set_on_stream([&](const auto&, kuap::stream* value, auto) {
    emitted.push_back(capture_stream(value));
  });
  fixture.start();

  fixture.transport_->deliver(coalesced);

  assert(emitted.size() == 3);
  assert(emitted[0].id == 3);
  assert(emitted[0].headers.empty());
  assert(emitted[0].body == "solo");
  assert(emitted[1].id == 1);
  assert(emitted[1].headers == "a: one\r\nc: three\r\n");
  assert(emitted[1].body == "hello one");
  assert(emitted[2].id == 2);
  assert(emitted[2].headers == "B: upper\r\nb: two\r\n");
  assert(emitted[2].body == "world two");
}

void completes_header_only_and_empty_data_streams() {
  connection_fixture fixture;
  std::vector<captured_stream> emitted;
  const std::string frames =
      encode_headers(10, KUAP_FLAG_END_STREAM, "kind: header-only\r\n") +
      encode_data(11, KUAP_FLAG_END_STREAM);

  fixture.conn_->set_on_stream([&](const auto&, kuap::stream* value, auto) {
    emitted.push_back(capture_stream(value));
  });
  fixture.start();

  fixture.transport_->deliver(frames);

  assert(emitted.size() == 2);
  assert(emitted[0].id == 10);
  assert(emitted[0].headers == "kind: header-only\r\n");
  assert(emitted[0].body.empty());
  assert(emitted[1].id == 11);
  assert(emitted[1].headers.empty());
  assert(emitted[1].body.empty());
}

void replies_only_to_ping_frames_requiring_ack() {
  connection_fixture fixture;
  std::size_t stream_calls = 0;

  fixture.conn_->set_on_stream(
      [&](const auto&, kuap::stream*, auto) { ++stream_calls; });
  fixture.start();

  fixture.transport_->deliver(encode_frame(4, KUAP_TYPE_PING, 0));
  fixture.transport_->deliver(encode_frame(5, KUAP_TYPE_PONG, 0));
  fixture.loop_.io_ctx().poll();

  assert(!fixture.transport_->has_pending_write());
  assert(stream_calls == 0);

  fixture.transport_->deliver(encode_frame(7, KUAP_TYPE_PING, KUAP_FLAG_ACK));
  fixture.loop_.io_ctx().poll();

  assert(fixture.transport_->has_pending_write());
  assert(fixture.transport_->pending_write_string() ==
         encode_frame(7, KUAP_TYPE_PONG, 0));
  assert(stream_calls == 0);

  fixture.transport_->finish_write(fixture.transport_->pending_write().size());
  assert(!fixture.transport_->has_pending_write());
}

void queues_output_and_handles_partial_writes() {
  connection_fixture fixture;
  std::size_t write_complete_calls = 0;

  fixture.conn_->set_on_write_complete(
      [&](const auto&) { ++write_complete_calls; });
  fixture.start();

  fixture.conn_->send("abc");
  fixture.conn_->send("def");
  fixture.loop_.io_ctx().poll();

  assert(fixture.transport_->write_calls() == 1);
  assert(fixture.transport_->pending_write_string() == "abc");
  assert(write_complete_calls == 0);

  fixture.transport_->finish_write(1);
  assert(fixture.transport_->write_calls() == 2);
  assert(fixture.transport_->pending_write_string() == "bcdef");
  assert(write_complete_calls == 0);

  fixture.transport_->finish_write(5);
  assert(!fixture.transport_->has_pending_write());
  assert(write_complete_calls == 1);
}

void tracks_highwater_and_pauses_and_resumes_reads() {
  connection_fixture fixture;
  std::vector<std::size_t> highwater_values;

  fixture.conn_->set_on_highwater(4,
                                  [&](const auto& conn, std::size_t waterline) {
                                    highwater_values.push_back(waterline);
                                    if (conn->is_highwater()) {
                                      conn->pause_read();
                                    } else {
                                      conn->resume_read();
                                    }
                                  });
  fixture.start();

  fixture.conn_->send("hello");
  fixture.loop_.io_ctx().poll();

  assert(fixture.conn_->is_highwater());
  assert(highwater_values.size() == 1);
  assert(highwater_values[0] == 5);

  fixture.loop_.io_ctx().poll();
  fixture.transport_->deliver(encode_frame(1, KUAP_TYPE_PONG, 0));
  assert(!fixture.transport_->has_pending_read());

  fixture.transport_->finish_write(3);
  fixture.loop_.io_ctx().poll();

  assert(!fixture.conn_->is_highwater());
  assert(highwater_values.size() == 2);
  assert(highwater_values[1] == 2);
  assert(fixture.transport_->pending_write_string() == "lo");
  assert(fixture.transport_->has_pending_read());

  fixture.transport_->finish_write(2);
  assert(!fixture.transport_->has_pending_write());
}

void read_timeout_closes_the_connection() {
  connection_fixture fixture;
  std::size_t close_calls = 0;

  fixture.conn_->read_timeout() = std::chrono::milliseconds(20);
  fixture.conn_->set_on_close([&](const auto&) { ++close_calls; });
  fixture.start();

  fixture.loop_.io_ctx().run_for(std::chrono::milliseconds(200));

  assert(!fixture.conn_->is_connected());
  assert(close_calls == 1);
  assert(fixture.transport_->cancel_calls() >= 1);
  assert(fixture.transport_->close_calls() >= 1);
}

void input_limit_invokes_callback_once_and_closes() {
  connection_fixture fixture;
  std::size_t limit_calls = 0;
  std::size_t reported_occupancy = 0;

  fixture.conn_->set_on_input_limit(4, [&](const auto&, std::size_t occupancy) {
    ++limit_calls;
    reported_occupancy = occupancy;
  });
  fixture.start();

  fixture.transport_->deliver("abcd");

  assert(limit_calls == 1);
  assert(reported_occupancy == 4);
  assert(fixture.conn_->is_input_limit());
  assert(!fixture.conn_->is_connected());
}

void skips_undefined_frame_types() {
  connection_fixture fixture;
  std::vector<captured_stream> emitted;
  const std::string frames = encode_frame(9, 0x04, 0, "unknown payload") +
                             encode_data(1, KUAP_FLAG_END_STREAM, "after");

  fixture.conn_->set_on_stream([&](const auto&, kuap::stream* value, auto) {
    emitted.push_back(capture_stream(value));
  });
  fixture.start();

  fixture.transport_->deliver(frames);

  assert(fixture.conn_->is_connected());
  assert(emitted.size() == 1);
  assert(emitted[0].id == 1);
  assert(emitted[0].body == "after");
}

void drains_queued_output_before_closing_after_peer_eof() {
  connection_fixture fixture;
  std::size_t close_calls = 0;

  fixture.conn_->set_on_close([&](const auto&) { ++close_calls; });
  fixture.start();

  fixture.transport_->deliver(encode_frame(9, KUAP_TYPE_PING, KUAP_FLAG_ACK));
  fixture.loop_.io_ctx().poll();
  assert(fixture.transport_->has_pending_write());

  fixture.transport_->finish_read(
      asio::error::make_error_code(asio::error::eof));

  assert(fixture.conn_->is_connected());
  assert(fixture.transport_->has_pending_write());
  assert(fixture.transport_->shutdown_calls() == 0);

  fixture.transport_->finish_write(fixture.transport_->pending_write().size());

  assert(fixture.conn_->is_connected());
  assert(fixture.transport_->shutdown_calls() == 1);
  assert(fixture.transport_->has_pending_shutdown());
  assert(close_calls == 0);

  fixture.transport_->finish_shutdown();

  assert(!fixture.conn_->is_connected());
  assert(close_calls == 1);
  assert(fixture.transport_->close_calls() >= 1);
}

void shutdown_drains_output_and_rejects_new_sends() {
  connection_fixture fixture;
  std::size_t close_calls = 0;

  fixture.conn_->set_on_close([&](const auto&) { ++close_calls; });
  fixture.start();

  fixture.conn_->send("buffered");
  fixture.loop_.io_ctx().poll();
  fixture.conn_->shutdown();
  fixture.loop_.io_ctx().poll();
  fixture.conn_->send("rejected");
  fixture.loop_.io_ctx().poll();
  fixture.conn_->shutdown();
  fixture.loop_.io_ctx().poll();

  assert(fixture.transport_->write_calls() == 1);
  assert(fixture.transport_->pending_write_string() == "buffered");
  assert(fixture.transport_->shutdown_calls() == 0);

  fixture.transport_->finish_write(fixture.transport_->pending_write().size());
  assert(fixture.conn_->is_connected());
  assert(fixture.transport_->shutdown_calls() == 1);

  fixture.transport_->finish_shutdown();
  assert(fixture.conn_->is_connected());
  assert(close_calls == 0);

  fixture.transport_->finish_read(
      asio::error::make_error_code(asio::error::eof));

  assert(!fixture.conn_->is_connected());
  assert(fixture.transport_->shutdown_calls() == 1);
  assert(close_calls == 1);
}

void shutdown_timeout_forces_close() {
  connection_fixture fixture;
  std::size_t close_calls = 0;

  fixture.conn_->shutdown_timeout() = std::chrono::milliseconds(20);
  fixture.conn_->set_on_close([&](const auto&) { ++close_calls; });
  fixture.start();

  fixture.conn_->shutdown();
  fixture.loop_.io_ctx().poll();

  assert(fixture.transport_->shutdown_calls() == 1);
  assert(fixture.transport_->has_pending_shutdown());
  assert(fixture.conn_->is_connected());

  fixture.loop_.io_ctx().run_for(std::chrono::milliseconds(200));

  assert(!fixture.conn_->is_connected());
  assert(close_calls == 1);
}

void write_error_discards_output_and_closes() {
  connection_fixture fixture;
  std::size_t close_calls = 0;

  fixture.conn_->set_on_close([&](const auto&) { ++close_calls; });
  fixture.start();
  fixture.conn_->send("queued");
  fixture.loop_.io_ctx().poll();

  fixture.transport_->finish_write(
      1, asio::error::make_error_code(asio::error::connection_reset));

  assert(!fixture.conn_->is_connected());
  assert(!fixture.transport_->has_pending_write());
  assert(close_calls == 1);
  assert(fixture.transport_->close_calls() >= 1);
}

void callback_exception_closes_connection_before_propagating() {
  connection_fixture fixture;
  bool caught = false;

  fixture.conn_->set_on_stream([](const auto&, kuap::stream*, timepoint) {
    throw std::runtime_error("stream callback failed");
  });
  fixture.start();

  try {
    fixture.transport_->deliver(
        encode_data(1, KUAP_FLAG_END_STREAM, "payload"));
  } catch (const std::runtime_error&) {
    caught = true;
  }

  assert(caught);
  assert(!fixture.conn_->is_connected());
  assert(fixture.transport_->close_calls() >= 1);
}

}  // namespace

int main() {
  triggers_activation_and_close_callbacks_once();
  parses_frame_split_across_reads();
  reassembles_coalesced_interleaved_streams();
  completes_header_only_and_empty_data_streams();
  replies_only_to_ping_frames_requiring_ack();
  queues_output_and_handles_partial_writes();
  tracks_highwater_and_pauses_and_resumes_reads();
  read_timeout_closes_the_connection();
  input_limit_invokes_callback_once_and_closes();
  skips_undefined_frame_types();
  drains_queued_output_before_closing_after_peer_eof();
  shutdown_drains_output_and_rejects_new_sends();
  shutdown_timeout_forces_close();
  write_error_discards_output_and_closes();
  callback_exception_closes_connection_before_propagating();
}
