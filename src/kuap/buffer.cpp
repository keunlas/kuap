#include <kuap/buffer.h>

#include <cstring>

#define EC_INVAL std::make_error_code(std::errc::invalid_argument)

namespace kuap {

std::error_code buffer::consume(std::size_t len) noexcept {
  if (len > readable()) return EC_INVAL;
  r_idx_ += len;
  return {};
}

std::error_code buffer::prepare(std::size_t len) {
  if (len <= writable()) return {};
  if (len + kCheapPrepend > max_size_) return EC_INVAL;
  if (writable() + prependable() < len + kCheapPrepend) {
    if (w_idx_ + len > max_size_) return EC_INVAL;
    // Grow the buffer so that len bytes are writable at the end.
    data_.resize(w_idx_ + len);
  } else {
    // Reclaim consumed bytes by moving readable data to kCheapPrepend.
    std::size_t content_size = readable();
    std::copy(begin_read(), begin_write(), begin_data() + kCheapPrepend);
    r_idx_ = kCheapPrepend;
    w_idx_ = r_idx_ + content_size;
  }
  return {};
}

std::error_code buffer::commit(std::size_t len) noexcept {
  if (len > writable()) return EC_INVAL;
  w_idx_ += len;
  return {};
}

std::error_code buffer::append(const void* data, std::size_t len) {
  if (auto ec = prepare(len); ec) return ec;
  std::memcpy(write_data(), data, len);
  w_idx_ += len;
  return {};
}

void buffer::clear(std::size_t init_size, std::size_t max_size) {
  std::string new_data(kCheapPrepend + init_size, '\0');
  max_size_ = max_size;
  data_.swap(new_data);
  r_idx_ = kCheapPrepend;
  w_idx_ = kCheapPrepend;
}

}  // namespace kuap
