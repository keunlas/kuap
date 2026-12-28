#include <kuap/buffer.h>

#include <algorithm>

namespace kuap {

buffer::buffer(std::size_t init_size)
    : data_(kCheapPrepend + init_size),
      reader_index_(kCheapPrepend),
      writer_index_(kCheapPrepend) {}

const char* buffer::read_data() const noexcept { return begin_read(); }

std::size_t buffer::readable() const noexcept {
  return writer_index_ - reader_index_;
}

std::error_code buffer::consume(std::size_t len) noexcept {
  if (len > readable()) {
    return std::make_error_code(std::errc::invalid_argument);
  }
  reader_index_ += len;
  return {};
}

char* buffer::write_data() noexcept { return begin_write(); }

std::size_t buffer::writable() const noexcept {
  return data_.size() - writer_index_;
}

void buffer::ensure_writeable(std::size_t len) {
  if (len <= writable()) return;
  if (writable() + prependable() < len + kCheapPrepend) {
    // Grow the buffer so that len bytes are writable at the end.
    data_.resize(writer_index_ + len);
  } else {
    // Reclaim consumed bytes by moving readable data to kCheapPrepend.
    std::size_t content_size = readable();
    std::copy(begin_read(), begin_write(), begin_data() + kCheapPrepend);
    reader_index_ = kCheapPrepend;
    writer_index_ = reader_index_ + content_size;
  }
}

std::error_code buffer::has_written(std::size_t len) {
  if (len > writable()) {
    return std::make_error_code(std::errc::invalid_argument);
  }
  writer_index_ += len;
  return {};
}

void buffer::append(const void* data, std::size_t len) {
  ensure_writeable(len);
  const char* d = static_cast<const char*>(data);
  std::copy(d, d + len, begin_write());
  writer_index_ += len;
}

std::size_t buffer::prependable() const noexcept { return reader_index_; }

void buffer::clear(std::size_t init_size) {
  std::vector<char> new_data(kCheapPrepend + init_size);
  data_.swap(new_data);
  reader_index_ = kCheapPrepend;
  writer_index_ = kCheapPrepend;
}

char* buffer::begin_data() noexcept { return data_.data(); }

const char* buffer::begin_data() const noexcept { return data_.data(); }

char* buffer::begin_write() noexcept { return begin_data() + writer_index_; }

const char* buffer::begin_write() const noexcept {
  return begin_data() + writer_index_;
}

char* buffer::begin_read() noexcept { return begin_data() + reader_index_; }

const char* buffer::begin_read() const noexcept {
  return begin_data() + reader_index_;
}

}  // namespace kuap
