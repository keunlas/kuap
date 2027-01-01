#ifndef KUAP_TEST_HELPER_FAKE_TRANSPORT_H_
#define KUAP_TEST_HELPER_FAKE_TRANSPORT_H_

#include <kuap/net/transport.h>

#include <asio.hpp>
#include <cassert>
#include <cstddef>
#include <cstring>
#include <functional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace kuap::test {

class fake_transport final : public kuap::net::transport_base {
 public:
  explicit fake_transport(asio::io_context& io_ctx, std::string peer = {})
      : io_ctx_(&io_ctx), peer_addr_(std::move(peer)) {}

  void async_read_some(asio::mutable_buffer buffer,
                       io_handler handler) override {
    assert(!read_handler_);
    ++read_calls_;
    read_buffer_ = buffer;
    read_handler_ = std::move(handler);
  }

  void async_write(std::vector<asio::const_buffer> buffers,
                   io_handler handler) override {
    assert(!write_handler_);
    ++write_calls_;
    pending_write_.clear();
    for (const auto& buffer : buffers) {
      const auto* bytes = static_cast<const unsigned char*>(buffer.data());
      pending_write_.insert(pending_write_.end(), bytes, bytes + buffer.size());
    }
    write_handler_ = std::move(handler);
  }

  void async_shutdown_send(shutdown_handler handler) override {
    assert(!shutdown_handler_);
    ++shutdown_calls_;
    shutdown_handler_ = std::move(handler);
  }

  void cancel() override {
    ++cancel_calls_;
    const auto aborted =
        asio::error::make_error_code(asio::error::operation_aborted);

    if (read_handler_) {
      auto handler = std::move(read_handler_);
      read_handler_ = {};
      asio::post(*io_ctx_, [handler = std::move(handler), aborted] {
        handler(aborted, 0);
      });
    }
    if (write_handler_) {
      auto handler = std::move(write_handler_);
      write_handler_ = {};
      pending_write_.clear();
      asio::post(*io_ctx_, [handler = std::move(handler), aborted] {
        handler(aborted, 0);
      });
    }
    if (shutdown_handler_) {
      auto handler = std::move(shutdown_handler_);
      shutdown_handler_ = {};
      asio::post(*io_ctx_,
                 [handler = std::move(handler), aborted] { handler(aborted); });
    }
  }

  void close() override {
    ++close_calls_;
    closed_ = true;
    read_handler_ = {};
    write_handler_ = {};
    shutdown_handler_ = {};
    pending_write_.clear();
  }

  std::string peer_addr() const override { return peer_addr_; }

  bool has_pending_read() const noexcept {
    return static_cast<bool>(read_handler_);
  }

  bool has_pending_write() const noexcept {
    return static_cast<bool>(write_handler_);
  }

  bool has_pending_shutdown() const noexcept {
    return static_cast<bool>(shutdown_handler_);
  }

  std::size_t pending_read_capacity() const noexcept {
    return read_buffer_.size();
  }

  const std::vector<unsigned char>& pending_write() const noexcept {
    return pending_write_;
  }

  std::string pending_write_string() const {
    return std::string(pending_write_.begin(), pending_write_.end());
  }

  std::size_t read_calls() const noexcept { return read_calls_; }
  std::size_t write_calls() const noexcept { return write_calls_; }
  std::size_t shutdown_calls() const noexcept { return shutdown_calls_; }
  std::size_t cancel_calls() const noexcept { return cancel_calls_; }
  std::size_t close_calls() const noexcept { return close_calls_; }
  bool is_closed() const noexcept { return closed_; }

  void deliver(std::string_view bytes) {
    assert(read_handler_);
    assert(bytes.size() <= read_buffer_.size());
    if (!bytes.empty()) {
      std::memcpy(read_buffer_.data(), bytes.data(), bytes.size());
    }
    auto handler = std::move(read_handler_);
    read_handler_ = {};
    handler({}, bytes.size());
  }

  void finish_read(const std::error_code& ec, std::size_t bytes = 0) {
    assert(read_handler_);
    assert(bytes <= read_buffer_.size());
    auto handler = std::move(read_handler_);
    read_handler_ = {};
    handler(ec, bytes);
  }

  void finish_write(std::size_t bytes, const std::error_code& ec = {}) {
    assert(write_handler_);
    assert(bytes <= pending_write_.size());
    auto handler = std::move(write_handler_);
    write_handler_ = {};
    pending_write_.clear();
    handler(ec, bytes);
  }

  void finish_shutdown(const std::error_code& ec = {}) {
    assert(shutdown_handler_);
    auto handler = std::move(shutdown_handler_);
    shutdown_handler_ = {};
    handler(ec);
  }

 private:
  asio::io_context* io_ctx_;
  std::string peer_addr_;
  io_handler read_handler_;
  asio::mutable_buffer read_buffer_{};
  io_handler write_handler_;
  shutdown_handler shutdown_handler_;
  std::vector<unsigned char> pending_write_;
  std::size_t read_calls_{0};
  std::size_t write_calls_{0};
  std::size_t shutdown_calls_{0};
  std::size_t cancel_calls_{0};
  std::size_t close_calls_{0};
  bool closed_{false};
};

}  // namespace kuap::test

#endif  // !KUAP_TEST_HELPER_FAKE_TRANSPORT_H_
