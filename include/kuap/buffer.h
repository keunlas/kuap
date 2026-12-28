#ifndef KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_BUFFER_H_
#define KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_BUFFER_H_

#include <kuap/frame.h>

#include <cstddef>
#include <system_error>
#include <vector>

namespace kuap {

/**
 * @brief A contiguous byte buffer with independent read and write positions.
 *
 * The buffer reserves kCheapPrepend bytes before the readable region and keeps
 * live data in the range [reader_index_, writer_index_). Consumed bytes remain
 * available for reuse when the buffer is compacted.
 */
class buffer {
 public:
  /// Number of bytes reserved at the front of the buffer for prepending data.
  static constexpr std::size_t kCheapPrepend = KUAP_FRAME_HEADER_LENGTH;

  /// Default number of writable bytes allocated at construction.
  static constexpr std::size_t kInitialSize = 1024UL;

  /**
   * @brief Constructs a buffer with the specified initial writable capacity.
   *
   * @param init_size Number of writable bytes allocated after the reserved
   *                  prepend space.
   */
  explicit buffer(std::size_t init_size = kInitialSize);

  /**
   * @brief Returns a pointer to the first readable byte.
   *
   * @return A read-only pointer to the readable data.
   */
  const char* read_data() const noexcept;

  /**
   * @brief Returns the number of unread bytes in the buffer.
   *
   * @return Number of bytes available for reading.
   */
  std::size_t readable() const noexcept;

  /**
   * @brief Advances the read position by the specified number of bytes.
   *
   * @param len Number of bytes to consume.
   * @return An empty error code on success, or
   *         std::errc::invalid_argument if len exceeds readable().
   */
  std::error_code consume(std::size_t len) noexcept;

  /**
   * @brief Returns a pointer to the beginning of the writable region.
   *
   * @return A pointer to the first writable byte.
   */
  char* write_data() noexcept;

  /**
   * @brief Returns the number of bytes available in the writable region.
   *
   * @return Number of contiguous bytes that can be written without resizing.
   */
  std::size_t writable() const noexcept;

  /**
   * @brief Ensures that at least len contiguous writable bytes are available.
   *
   * Reclaims consumed space when possible; otherwise, grows the internal
   * storage.
   *
   * @param len Number of contiguous writable bytes required.
   */
  void ensure_writeable(std::size_t len);

  /**
   * @brief Commits len bytes that were written directly to write_data().
   *
   * Call this after writing into the writable region to make the bytes
   * available for reading.
   *
   * @param len Number of bytes written.
   * @return An empty error code on success, or
   *         std::errc::invalid_argument if len exceeds writable().
   */
  std::error_code has_written(std::size_t len);

  /**
   * @brief Appends len bytes to the end of the readable data.
   *
   * @param data Pointer to the bytes to append.
   * @param len Number of bytes to append.
   */
  void append(const void* data, std::size_t len);

  /**
   * @brief Returns the number of reserved bytes before the readable region.
   *
   * @return Number of bytes available before read_data().
   */
  std::size_t prependable() const noexcept;

  /**
   * @brief Discards all buffered data and resets the buffer positions.
   *
   * Replaces the backing storage with a writable region of init_size bytes
   * after the reserved prepend space.
   *
   * @param init_size Number of writable bytes allocated after the reserved
   *                  prepend space.
   */
  void clear(std::size_t init_size = kInitialSize);

 private:
  /// Returns a pointer to the start of the internal storage.
  char* begin_data() noexcept;

  /// Returns a read-only pointer to the start of the internal storage.
  const char* begin_data() const noexcept;

  /// Returns a pointer to the current write position.
  char* begin_write() noexcept;

  /// Returns a read-only pointer to the current write position.
  const char* begin_write() const noexcept;

  /// Returns a pointer to the current read position.
  char* begin_read() noexcept;

  /// Returns a read-only pointer to the current read position.
  const char* begin_read() const noexcept;

  /// Backing storage for the buffer.
  std::vector<char> data_;

  /// Index of the first readable byte in data_.
  std::size_t reader_index_;

  /// Index of the next byte to write in data_.
  std::size_t writer_index_;
};

}  // namespace kuap

#endif  // !KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_BUFFER_H_
