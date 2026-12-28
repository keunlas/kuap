#include <kuap/net/connection.h>

#include <format>
#include <system_error>
#include <utility>
#include <vector>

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

}  // namespace

namespace kuap::net {

timepoint now() { return std::chrono::steady_clock::now(); }

connection::connection(eventloop* loop, asio::ip::tcp::socket socket)
    : loop_(loop),
      socket_(std::move(socket)),
      read_timedout_timer_(loop_->io_ctx()),
      read_timeout_(std::chrono::minutes(kReadTimeout)),
      highwater_mark_(kHighWaterSize),
      on_highwater_(default_highwater_cb) {
  asio::error_code ec;
  auto ep = socket_.remote_endpoint(ec);
  if (!ec) {
    peer_addr_ = std::format("{}:{}", ep.address().to_string(), ep.port());
  }
}

connection::~connection() { connected_ = false; }

const std::string& connection::peer_addr() const { return peer_addr_; }

eventloop* connection::loop() const { return loop_; }

bool connection::is_connected() const { return connected_; }

bool connection::is_highwater() const noexcept {
  return out_bytes_ > highwater_mark_;
}

std::size_t& connection::highwater_mark() noexcept { return highwater_mark_; }

const std::size_t& connection::highwater_mark() const noexcept {
  return highwater_mark_;
}

std::chrono::steady_clock::duration& connection::read_timeout() noexcept {
  return read_timeout_;
}

const std::chrono::steady_clock::duration& connection::read_timeout()
    const noexcept {
  return read_timeout_;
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

void connection::set_on_write_complete(write_complete_cb cb) {
  on_write_complete_ = std::move(cb);
}

void connection::start() {
  auto self = shared_from_this();
  loop_->post([this, self]() {
    if (!connected_ && !eof_) {
      connected_ = true;
      if (on_connection_) on_connection_(self);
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

void connection::shutdown_write() {
  auto self = shared_from_this();
  loop_->post([this, self] {
    if (!connected_) return;
    asio::error_code ignored;
    socket_.shutdown(asio::ip::tcp::socket::shutdown_send, ignored);
  });
}

void connection::force_close() {
  auto self = shared_from_this();
  loop_->post([this, self]() {
    if (!connected_) return;
    connected_ = false;
    std::error_code ignored;
    socket_.cancel(ignored);
    socket_.close(ignored);
    if (!writing_) {
      out_queue_.clear();
      out_bytes_ = 0;
    }
    if (on_close_) on_close_(self);
  });
}

void connection::pause_read() {
  auto self = shared_from_this();
  loop_->post([this, self]() { read_paused_ = true; });
}

void connection::resume_read() {
  auto self = shared_from_this();
  loop_->post([this, self]() {
    read_paused_ = false;
    if (connected_ && !eof_) arm_read();
  });
}

void connection::arm_read() {
  if (!connected_ || eof_ || reading_ || read_paused_) return;
  reading_ = true;
  auto self = shared_from_this();

  read_timedout_timer_.expires_after(read_timeout_);
  read_timedout_timer_.async_wait([self](std::error_code ec) {
    if (!ec) {
      self->read_timedout_ = true;
      self->read_cancel_sig_.emit(asio::cancellation_type::terminal);
    }
  });

  input_.ensure_writeable(kInputBufferSize);
  socket_.async_read_some(
      asio::buffer(input_.write_data(), input_.writable()),
      asio::bind_cancellation_slot(
          read_cancel_sig_.slot(),
          [this, self](const std::error_code& ec, std::size_t n) {
            read_timedout_timer_.cancel();
            reading_ = false;
            if (!connected_) {
              return;
            }
            if (ec) {
              handle_error(ec);
              return;
            }
            input_.has_written(n);
            parse_frame();
            if (connected_ && !read_paused_ && !eof_) {
              arm_read();
            }
          }));
}

void connection::parse_frame() {
  while (input_.readable() >= KUAP_FRAME_HEADER_LENGTH) {
    std::error_code ec;
    auto fhdr = kuap::frame::header::parse(input_.read_data(),
                                           KUAP_FRAME_HEADER_LENGTH, ec);
    if (ec) return;
    const std::size_t frame_size = KUAP_FRAME_HEADER_LENGTH + fhdr.body_len;
    if (input_.readable() < frame_size) break;
    std::string_view payload(input_.read_data() + KUAP_FRAME_HEADER_LENGTH,
                             fhdr.body_len);
    parse_stream(fhdr, payload);
    input_.consume(frame_size);
  }
}

void connection::parse_stream(const frame::header& fhdr,
                              std::string_view payload) {
  // PING -> PONG
  if (fhdr.type == KUAP_TYPE_PING) {
    if ((fhdr.flags & KUAP_FLAG_ACK) != 0) {
      send(pong(fhdr.stream_id).to_nstream());
    }
  }
  // Normal Stream (header + data)
  else if (fhdr.type == KUAP_TYPE_HEADER || fhdr.type == KUAP_TYPE_DATA) {
    auto it = streams_.try_emplace(fhdr.stream_id, fhdr.stream_id).first;
    if (fhdr.type == KUAP_TYPE_HEADER) {
      it->second.append_headers(payload);
    } else {
      it->second.append_body(payload);
    }
    if ((fhdr.flags & KUAP_FLAG_END_STREAM) != 0) {
      if (on_stream_) on_stream_(shared_from_this(), &it->second, now());
      streams_.erase(it);
    }
  }
}

void connection::arm_write(std::string msg) {
  if (!connected_ || msg.empty()) return;
  out_bytes_ += msg.size();
  out_queue_.push_back(std::move(msg));
  if (out_bytes_ > highwater_mark_) {
    if (on_highwater_) {
      on_highwater_(shared_from_this(), out_bytes_);
    }
  }
  if (connected_ && !writing_) handle_write();
}

void connection::handle_write() {
  writing_ = true;
  auto self = shared_from_this();
  std::vector<asio::const_buffer> bufs;
  bufs.reserve(out_queue_.size());
  for (const std::string& data_chunk : out_queue_) {
    bufs.emplace_back(asio::buffer(data_chunk));
  }
  asio::async_write(socket_, bufs,
                    [this, self, n = out_queue_.size()](
                        const std::error_code& ec, std::size_t) {
                      writing_ = false;
                      if (ec) {
                        if (ec == asio::error::operation_aborted) {
                          out_queue_.clear();
                          out_bytes_ = 0;
                        }
                        handle_error(ec);
                        return;
                      }
                      if (!connected_) {
                        out_queue_.clear();
                        out_bytes_ = 0;
                        return;
                      }
                      for (std::size_t i = 0; i < n; ++i) {
                        out_bytes_ -= out_queue_.front().size();
                        out_queue_.pop_front();
                      }
                      if (read_paused_ && out_bytes_ < highwater_mark_) {
                        if (on_highwater_) {
                          on_highwater_(shared_from_this(), out_bytes_);
                        }
                      }
                      if (!out_queue_.empty()) {
                        handle_write();
                      } else {
                        if (on_write_complete_) {
                          on_write_complete_(self);
                        }
                      }
                    });
}

void connection::handle_error(const std::error_code& ec) {
  if ((ec == asio::error::eof) ||
      (ec == asio::error::operation_aborted && read_timedout_)) {
    std::error_code ignore;
    socket_.shutdown(asio::ip::tcp::socket::shutdown_receive, ignore);
    eof_ = true;
    input_.clear();
    return;
  }
  if (ec == asio::error::operation_aborted) {
    return;
  }

  force_close();
}

}  // namespace kuap::net
