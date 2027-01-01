#include <kuap/net/connection.h>

#include <exception>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#define SAFE_CALLBACK(...)   \
  do {                       \
    try {                    \
      __VA_ARGS__;           \
    } catch (...) {          \
      force_close_on_loop(); \
      throw;                 \
    }                        \
  } while (false)

namespace {

static kuap::frame::header pong(uint32_t stream_id) {
  kuap::frame::header pong{};
  pong.body_len = 0;
  pong.type = KUAP_TYPE_PONG;
  pong.flags = 0;
  pong.stream_id = stream_id;
  return pong;
}

static void default_highwater_cb(const kuap::net::connection_ptr& conn,
                                 std::size_t /* curr_waterline */) {
  if (conn->is_highwater()) {
    conn->pause_read();
  } else {
    conn->resume_read();
  }
}

static bool is_transient_error(const std::error_code& ec) {
  return ec == asio::error::try_again || ec == asio::error::interrupted ||
         ec == asio::error::would_block;
}

}  // namespace

namespace kuap::net {

timepoint now() { return std::chrono::steady_clock::now(); }

connection::connection(eventloop* loop, asio::ip::tcp::socket socket)
    : connection(loop, std::make_shared<transport>(std::move(socket))) {}

connection::connection(eventloop* loop,
                       std::shared_ptr<transport_base> transport)
    : loop_(loop),
      transport_(std::move(transport)),
      read_timeout_(std::chrono::minutes(kReadTimeout)),
      read_timeout_timer_(loop_->io_ctx()),
      shutdown_timeout_(std::chrono::seconds(kShutdownTimeout)),
      shutdown_timeout_timer_(loop_->io_ctx()),
      highwater_mark_(kHighWaterSize),
      on_highwater_(default_highwater_cb) {
  peer_addr_ = transport_->peer_addr();
}

connection::~connection() { state_ = conn_state::closed; }

const std::string& connection::peer_addr() const { return peer_addr_; }

eventloop* connection::loop() const { return loop_; }

bool connection::is_connected() const { return state_ == conn_state::active; }

bool connection::is_highwater() const noexcept {
  return out_bytes_ > highwater_mark_;
}

std::size_t& connection::highwater_mark() noexcept { return highwater_mark_; }

const std::size_t& connection::highwater_mark() const noexcept {
  return highwater_mark_;
}

bool connection::is_input_limit() const noexcept {
  return input_limit_triggered_;
}

std::size_t& connection::input_limit() noexcept { return input_limit_; }

const std::size_t& connection::input_limit() const noexcept {
  return input_limit_;
}

std::chrono::steady_clock::duration& connection::read_timeout() noexcept {
  return read_timeout_;
}

const std::chrono::steady_clock::duration& connection::read_timeout()
    const noexcept {
  return read_timeout_;
}

std::chrono::steady_clock::duration& connection::shutdown_timeout() noexcept {
  return shutdown_timeout_;
}

const std::chrono::steady_clock::duration& connection::shutdown_timeout()
    const noexcept {
  return shutdown_timeout_;
}

void connection::set_on_connection(connection_cb cb) {
  on_connection_ = std::move(cb);
}

void connection::set_on_stream(stream_cb cb) { on_stream_ = std::move(cb); }

void connection::set_on_close(close_cb cb) { on_close_ = std::move(cb); }

void connection::set_on_highwater(std::size_t highwater_mark, highwater_cb cb) {
  highwater_mark_ = highwater_mark;
  on_highwater_ = std::move(cb);
}

void connection::set_on_input_limit(std::size_t input_limit,
                                    input_limit_cb callback) {
  input_limit_ = input_limit;
  on_input_limit_ = std::move(callback);
}

void connection::set_on_write_complete(write_complete_cb cb) {
  on_write_complete_ = std::move(cb);
}

void connection::start() {
  auto self = shared_from_this();
  loop_->post([this, self]() {
    if (state_ == conn_state::idle) {
      state_ = conn_state::active;
      if (on_connection_) SAFE_CALLBACK(on_connection_(self));
      arm_read();
    }
  });
}

void connection::send(std::string msg) {
  auto self = shared_from_this();
  loop_->post([this, self, msg = std::move(msg)]() mutable {
    arm_write(std::move(msg));
  });
}

void connection::shutdown() {
  auto self = shared_from_this();
  loop_->post([this, self] {
    if (state_ != conn_state::active) return;
    if (wstate_ == write_state::shutdown_pending ||
        wstate_ == write_state::writing_shutdown_pending ||
        wstate_ == write_state::shutting_down ||
        wstate_ == write_state::shutdown) {
      return;
    }
    if (wstate_ == write_state::writing) {
      wstate_ = write_state::writing_shutdown_pending;
      return;
    }

    wstate_ = write_state::shutdown_pending;
    if (out_queue_.empty()) {
      shutdown_write();
    } else {
      handle_write();
    }
  });
}

void connection::shutdown_write() {
  if (state_ != conn_state::active) return;
  if (wstate_ != write_state::shutdown_pending) return;
  if (!out_queue_.empty()) return;
  // Wait for the transport shutdown (for example TLS close_notify) before
  // finalizing the connection.
  wstate_ = write_state::shutting_down;
  auto self = shared_from_this();
  shutdown_timeout_timer_.expires_after(shutdown_timeout_);
  shutdown_timeout_timer_.async_wait([this, self](const std::error_code& ec) {
    if (ec) return;
    if (state_ != conn_state::active) return;
    if (wstate_ != write_state::shutting_down) return;
    force_close_on_loop();
  });
  transport_->async_shutdown_send([this, self](const std::error_code& ec) {
    shutdown_timeout_timer_.cancel();
    if (state_ != conn_state::active) return;
    if (ec) {
      force_close_on_loop();
      return;
    }
    if (wstate_ == write_state::shutting_down) {
      wstate_ = write_state::shutdown;
    }
    maybe_finish_close();
  });
}

void connection::force_close() {
  auto self = shared_from_this();
  loop_->post([this, self]() { force_close_on_loop(); });
}

void connection::pause_read() {
  auto self = shared_from_this();
  loop_->post([this, self]() {
    if (state_ == conn_state::closed) return;
    if (rstate_ == read_state::reading) {
      rstate_ = read_state::reading_paused;
    } else if (rstate_ == read_state::idle) {
      rstate_ = read_state::paused;
    }
  });
}

void connection::resume_read() {
  auto self = shared_from_this();
  loop_->post([this, self]() {
    if (state_ == conn_state::closed) return;
    switch (rstate_) {
      case read_state::reading_paused:
        rstate_ = read_state::reading;
        return;
      case read_state::paused:
      case read_state::idle:
        rstate_ = read_state::idle;
        if (state_ == conn_state::active) arm_read();
        return;
      case read_state::reading:
      case read_state::eof:
        return;
    }
  });
}

void connection::arm_read() {
  if (state_ != conn_state::active) return;
  if (rstate_ != read_state::idle) return;

  if (streams_total_bytes_ + input_.readable() >= input_limit_) {
    trigger_input_limit();
    return;
  }

  rstate_ = read_state::reading;
  auto self = shared_from_this();

  const std::uint64_t generation = ++read_generation_;
  auto timed_out = std::make_shared<bool>(false);
  read_timeout_timer_.expires_after(read_timeout_);
  read_timeout_timer_.async_wait(
      [this, self, timed_out, generation](std::error_code ec) {
        if (ec) return;
        if (state_ != conn_state::active) return;
        if (rstate_ != read_state::reading &&
            rstate_ != read_state::reading_paused) {
          return;
        }
        if (generation != read_generation_) return;
        *timed_out = true;
        transport_->cancel();
      });

  input_.prepare(kInputBufferSize);
  transport_->async_read_some(
      asio::buffer(input_.write_data(), input_.writable()),
      [this, self, timed_out](const std::error_code& ec, std::size_t n) {
        read_timeout_timer_.cancel();
        if (rstate_ == read_state::reading) {
          rstate_ = read_state::idle;
        } else if (rstate_ == read_state::reading_paused) {
          rstate_ = read_state::paused;
        }
        if (state_ != conn_state::active) {
          input_.clear(0);
          return;
        }
        if (ec || n == 0) {
          handle_error(io_direction::read, ec, n, *timed_out);
          return;
        }
        input_.commit(n);
        if (streams_total_bytes_ + input_.readable() >= input_limit_) {
          trigger_input_limit();
          return;
        }
        parse_frame();
        if (state_ == conn_state::active && rstate_ == read_state::idle) {
          arm_read();
        }
      });
}

void connection::parse_frame() {
  while (input_.readable() >= KUAP_FRAME_HEADER_LENGTH) {
    std::error_code ec;
    auto fhdr = kuap::frame::header::parse(input_.read_data(),
                                           KUAP_FRAME_HEADER_LENGTH, ec);
    (void)ec;  // There is no possibility of an parse error.

    if (!frame::header::is_valid_type(fhdr.type)) {
      handle_error(io_direction::read,
                   std::make_error_code(std::errc::invalid_argument),
                   KUAP_FRAME_HEADER_LENGTH);
      return;
    }

    const std::size_t frame_size = KUAP_FRAME_HEADER_LENGTH + fhdr.body_len;
    if (input_.readable() < frame_size) break;
    std::string_view payload(input_.read_data() + KUAP_FRAME_HEADER_LENGTH,
                             fhdr.body_len);
    parse_stream(fhdr, payload);
    if (input_limit_triggered_ || state_ != conn_state::active) return;
    input_.consume(frame_size);
  }
}

void connection::parse_stream(const frame::header& fhdr,
                              std::string_view payload) {
  // PING
  if (fhdr.type == KUAP_TYPE_PING) {
    if ((fhdr.flags & KUAP_FLAG_ACK) != 0) {
      send(pong(fhdr.stream_id).to_nstream());
    }
    return;
  }

  // PONG
  if (fhdr.type == KUAP_TYPE_PONG) return;  // do nothing

  // HEADER or DATA
  if (fhdr.type == KUAP_TYPE_HEADER || fhdr.type == KUAP_TYPE_DATA) {
    auto it = streams_.find(fhdr.stream_id);
    if (it == streams_.end()) {
      it = streams_.try_emplace(fhdr.stream_id, fhdr.stream_id).first;
    }
    auto& entry = it->second;
    if (fhdr.type == KUAP_TYPE_HEADER) {
      entry.value.append_headers(payload);
    } else {
      entry.value.append_body(payload);
    }
    entry.bytes += payload.size();
    streams_total_bytes_ += payload.size();

    if ((fhdr.flags & KUAP_FLAG_END_STREAM)) {
      if (on_stream_) {
        SAFE_CALLBACK(on_stream_(shared_from_this(), &entry.value, now()));
      }
      streams_total_bytes_ -= entry.bytes;
      streams_.erase(it);
    }
    return;
  }

  handle_error(io_direction::read,
               std::make_error_code(std::errc::invalid_argument),
               KUAP_FRAME_HEADER_LENGTH);
}

void connection::arm_write(std::string msg) {
  if (state_ != conn_state::active) return;
  if (wstate_ != write_state::idle && wstate_ != write_state::writing) {
    return;
  }
  if (msg.empty()) return;
  out_bytes_ += msg.size();
  out_queue_.push_back(std::make_shared<std::string>(std::move(msg)));
  if (on_highwater_ && (out_bytes_ > highwater_mark_)) {
    SAFE_CALLBACK(on_highwater_(shared_from_this(), out_bytes_));
  }
  if (state_ == conn_state::active && wstate_ == write_state::idle) {
    handle_write();
  }
}

void connection::handle_write() {
  if (state_ != conn_state::active) return;
  if (wstate_ != write_state::idle &&
      wstate_ != write_state::shutdown_pending) {
    return;
  }
  if (out_queue_.empty()) return;
  wstate_ = wstate_ == write_state::shutdown_pending
                ? write_state::writing_shutdown_pending
                : write_state::writing;
  auto self = shared_from_this();

  std::vector<std::shared_ptr<std::string>> pinned;
  pinned.reserve(out_queue_.size());
  std::vector<asio::const_buffer> bufs;
  bufs.reserve(out_queue_.size());
  for (const auto& data_chunk : out_queue_) {
    pinned.push_back(data_chunk);
    bufs.emplace_back(asio::buffer(*data_chunk));
  }
  transport_->async_write(
      std::move(bufs),
      [this, self, pinned = std::move(pinned)](const std::error_code& ec,
                                               std::size_t bytes_transferred) {
        if (wstate_ == write_state::writing) {
          wstate_ = write_state::idle;
        } else if (wstate_ == write_state::writing_shutdown_pending) {
          wstate_ = write_state::shutdown_pending;
        }
        if (state_ != conn_state::active) return;
        const std::size_t bytes_before = out_bytes_;
        consume_output(bytes_transferred);
        const std::size_t bytes_after = out_bytes_;
        if (ec) {
          handle_error(io_direction::write, ec, bytes_transferred);
          return;
        }
        if (bytes_transferred == 0) {
          handle_error(io_direction::write, ec, 0);
          return;
        }
        if ((on_highwater_) &&
            (rstate_ == read_state::paused ||
             rstate_ == read_state::reading_paused) &&
            (bytes_before > highwater_mark_ / 2 &&
             bytes_after <= highwater_mark_ / 2)) {
          SAFE_CALLBACK(on_highwater_(self, out_bytes_));
        }
        if (state_ != conn_state::active) return;
        if (!out_queue_.empty()) {
          handle_write();
          return;
        }
        if (wstate_ == write_state::shutdown_pending) {
          shutdown_write();
        }
        if (on_write_complete_) SAFE_CALLBACK(on_write_complete_(self));
        if (state_ == conn_state::active) {
          maybe_finish_close();
        }
      });
}

void connection::consume_output(std::size_t bytes) {
  if (bytes > out_bytes_) bytes = out_bytes_;
  while (bytes > 0 && !out_queue_.empty()) {
    std::string& front = *out_queue_.front();
    if (bytes < front.size()) {
      front.erase(0, bytes);
      out_bytes_ -= bytes;
      return;
    }
    bytes -= front.size();
    out_bytes_ -= front.size();
    out_queue_.pop_front();
  }
}

void connection::handle_error(io_direction direction, const std::error_code& ec,
                              std::size_t bytes_transferred,
                              bool read_timed_out) {
  if (state_ != conn_state::active) return;

  // handle write error
  if (direction == io_direction::write) {
    if (ec) {
      force_close_on_loop();
      return;
    }
  }

  // handle read error
  if (direction == io_direction::read) {
    if (read_timed_out) {
      force_close_on_loop();
      return;
    }
    if (ec == std::errc::invalid_argument) {
      force_close_on_loop();
      return;
    }
    if (ec == asio::error::eof || (!ec && bytes_transferred == 0)) {
      handle_close();
      return;
    }
    if (is_transient_error(ec)) {
      arm_read();
      return;
    }
  }

  // Cancellation from force_close() or final cleanup is ignored by the
  // closed-state guard above. Any other abort while connected leaves the
  // socket state uncertain.
  force_close_on_loop();
}

void connection::handle_close() {
  if (state_ != conn_state::active) return;
  if (rstate_ == read_state::eof) return;
  rstate_ = read_state::eof;

  switch (wstate_) {
    case write_state::idle:
      wstate_ = write_state::shutdown_pending;
      break;
    case write_state::writing:
      wstate_ = write_state::writing_shutdown_pending;
      break;
    case write_state::shutdown_pending:
    case write_state::writing_shutdown_pending:
    case write_state::shutting_down:
    case write_state::shutdown:
      break;
  }
  maybe_finish_close();
}

void connection::maybe_finish_close() {
  if (state_ != conn_state::active) return;
  if (rstate_ != read_state::eof) return;
  if (wstate_ == write_state::writing ||
      wstate_ == write_state::writing_shutdown_pending ||
      wstate_ == write_state::shutting_down) {
    return;
  }
  if (!out_queue_.empty()) return;
  if (wstate_ == write_state::idle) {
    wstate_ = write_state::shutdown_pending;
  }
  if (wstate_ == write_state::shutdown_pending) {
    shutdown_write();
    return;
  }
  finalize_connection();
}

void connection::force_close_on_loop() { finalize_connection(); }

void connection::trigger_input_limit() {
  if (input_limit_triggered_) return;
  input_limit_triggered_ = true;

  auto self = shared_from_this();
  if (on_input_limit_) {
    SAFE_CALLBACK(
        on_input_limit_(self, streams_total_bytes_ + input_.readable()));
  }
  force_close_on_loop();
}

void connection::finalize_connection() {
  if (state_ == conn_state::closed) return;
  if (state_ == conn_state::idle) return;
  auto self = shared_from_this();

  const bool read_in_flight =
      rstate_ == read_state::reading || rstate_ == read_state::reading_paused;

  state_ = conn_state::closed;
  wstate_ = write_state::shutdown;
  rstate_ = read_state::eof;

  read_timeout_timer_.cancel();
  shutdown_timeout_timer_.cancel();
  transport_->cancel();
  transport_->close();

  out_queue_.clear();
  out_bytes_ = 0;
  streams_.clear();
  streams_total_bytes_ = 0;
  if (!read_in_flight) input_.clear(0);

  std::exception_ptr callback_error;
  if (on_connection_) {
    try {
      on_connection_(self);
    } catch (...) {
      callback_error = std::current_exception();
    }
  }
  if (on_close_) {
    try {
      on_close_(self);
    } catch (...) {
      if (!callback_error) callback_error = std::current_exception();
    }
  }
  if (callback_error) std::rethrow_exception(callback_error);
}

}  // namespace kuap::net

#undef SAFE_CALLBACK
