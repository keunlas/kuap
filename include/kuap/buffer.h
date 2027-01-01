#ifndef KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_BUFFER_H_
#define KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_BUFFER_H_

#include <kuap/frame.h>

#include <cstddef>
#include <numeric>
#include <string>
#include <system_error>

namespace kuap {

class buffer {
 public:
  /// Bytes reserved before the readable region for prepending.
  static constexpr std::size_t kCheapPrepend = KUAP_FRAME_HEADER_LENGTH;
  /// Default initial capacity in bytes.
  static constexpr std::size_t kInitialSize = 4096UL;
  /// Default maximum capacity in bytes.
  static constexpr std::size_t kMaxSize = std::numeric_limits<size_t>::max();

  /// Constructs a buffer with init_size writable bytes and max_size capacity.
  explicit buffer(std::size_t init_size = kInitialSize,
                  std::size_t max_size = kMaxSize)
      : data_(kCheapPrepend + init_size, '\0'),
        r_idx_(kCheapPrepend),
        w_idx_(kCheapPrepend),
        max_size_(max_size) {}

  /// Returns the number of bytes currently allocated by the backing string.
  std::size_t capacity() const noexcept { return data_.capacity(); }

  /// Returns a pointer to the readable bytes.
  const char* read_data() const noexcept { return begin_read(); }

  /// Returns the number of readable bytes.
  std::size_t readable() const noexcept { return w_idx_ - r_idx_; }

  /// Returns a pointer to the writable region.
  char* write_data() noexcept { return begin_write(); }

  /// Returns the number of writable bytes.
  std::size_t writable() const noexcept { return data_.size() - w_idx_; }

  /// Returns the end of the prependable region.
  char* prepend_end() noexcept { return begin_read(); }

  /// Returns the number of bytes available before the readable region.
  std::size_t prependable() const noexcept { return r_idx_; }

  /// Advances the read index by len or returns invalid_argument.
  std::error_code consume(std::size_t len) noexcept;

  /**
   * @brief Ensures len writable bytes are available, compacting or growing.
   *
   * @return An empty code on success, or invalid_argument if len cannot fit
   *         within max_size.
   */
  std::error_code prepare(std::size_t len);

  /// Advances the write index by len or returns invalid_argument.
  std::error_code commit(std::size_t len) noexcept;

  /// Appends len bytes, growing or compacting storage as needed.
  std::error_code append(const void* data, std::size_t len);

  /// Resets storage to init_size writable bytes and sets max_size.
  void clear(std::size_t init_size = kInitialSize,
             std::size_t max_size = kMaxSize);

 private:
  /// Returns a pointer to the start of the internal storage.
  char* begin_data() noexcept { return data_.data(); }
  /// Returns a read-only pointer to the start of the internal storage.
  const char* begin_data() const noexcept { return data_.data(); }
  /// Returns a pointer to the current write position.
  char* begin_write() noexcept { return begin_data() + w_idx_; }
  /// Returns a read-only pointer to the current write position.
  const char* begin_write() const noexcept { return begin_data() + w_idx_; }
  /// Returns a pointer to the current read position.
  char* begin_read() noexcept { return begin_data() + r_idx_; }
  /// Returns a read-only pointer to the current read position.
  const char* begin_read() const noexcept { return begin_data() + r_idx_; }

 private:
  /// Backing storage for the buffer.
  std::string data_;
  /// Index of the first readable byte in data_.
  std::size_t r_idx_;
  /// Index of the next byte to write in data_.
  std::size_t w_idx_;
  /// Maximum backing capacity in bytes.
  std::size_t max_size_;
};

}  // namespace kuap

#endif  // !KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_BUFFER_H_
