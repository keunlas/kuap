#ifndef KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_FRAME_H_
#define KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_FRAME_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <system_error>

/*
 * Frame layout (field lengths are in bytes; multi-byte fields use network byte
 * order):
 *
 *   Frame {
 *     Body Length (3),
 *     Frame Type (1),
 *     Frame Flags (1),
 *     Stream ID (4),
 *     Body (0..16777215),
 *   }
 *
 * The fixed frame header is 9 bytes long, and the maximum body length is
 * 16,777,215 bytes.
 */

/// Maximum total frame size in bytes, including the header and body.
#define KUAP_FRAME_MAX_SIZE 16777224U
/// Fixed frame header length in bytes.
#define KUAP_FRAME_HEADER_LENGTH 9U
/// Maximum frame body length in bytes.
#define KUAP_FRAME_PAYLOAD_MAX_SIZE 16777215U

/// Data frame type.
#define KUAP_TYPE_DATA 0x0
/// Header frame type.
#define KUAP_TYPE_HEADER 0x1
/// Ping frame type.
#define KUAP_TYPE_PING 0x2
/// Pong frame type.
#define KUAP_TYPE_PONG 0x3

/// Frame flag indicating the end of a stream.
#define KUAP_FLAG_END_STREAM 0x01
/// Frame flag indicating the PING frame requires a Pong frame in response.
#define KUAP_FLAG_ACK 0x01

namespace kuap::frame {

/**
 * @brief Header of a KUAP frame.
 *
 * The serialized header is fixed at 9 bytes. Multi-byte integer fields use
 * network byte order (big-endian) on the wire.
 */
struct header {
  /// Length of the frame body in bytes.
  uint32_t body_len;
  /// Frame type value, such as KUAP_TYPE_DATA.
  uint8_t type;
  /// Bitmask of frame flags, such as KUAP_FLAG_END_STREAM.
  uint8_t flags;
  /// Identifier of the stream to which this frame belongs.
  uint32_t stream_id;

  /**
   * @brief Serializes the header into a network-order byte string.
   *
   * @return A 9-byte header string, or an empty string if serialization fails.
   */
  std::string to_nstream() const;

  /**
   * @brief Serializes the header into a string.
   *
   * The string is resized to KUAP_FRAME_HEADER_LENGTH before writing.
   *
   * @param nstr Output string that receives the encoded header.
   * @return An empty error code on success, or an error code on failure.
   */
  std::error_code to_nstream(std::string& nstr) const;

  /**
   * @brief Serializes the header into a caller-provided buffer.
   *
   * @param buf Output buffer with room for at least
   *            KUAP_FRAME_HEADER_LENGTH bytes.
   * @param len Size of buf in bytes.
   * @return An empty error code on success, or
   *         std::errc::invalid_argument if buf is null,
   *         std::errc::result_out_of_range if len is smaller than
   *         KUAP_FRAME_HEADER_LENGTH, or std::errc::value_too_large if
   *         body_len exceeds KUAP_FRAME_PAYLOAD_MAX_SIZE.
   */
  std::error_code to_nstream(void* buf, std::size_t len) const noexcept;

  /**
   * @brief Parses the header from network-order bytes.
   *
   * @param nstr Input bytes containing the encoded header.
   * @return An empty error code on success, or
   *         std::errc::invalid_argument if fewer than
   *         KUAP_FRAME_HEADER_LENGTH bytes are provided.
   */
  std::error_code from_nstream(std::string_view nstr) noexcept;

  /**
   * @brief Parses the header from a caller-provided byte buffer.
   *
   * @param buf Pointer to the encoded header bytes.
   * @param len Number of available bytes in buf.
   * @return An empty error code on success, or
   *         std::errc::invalid_argument if buf is null or len is smaller
   *         than KUAP_FRAME_HEADER_LENGTH.
   */
  std::error_code from_nstream(const void* buf, std::size_t len) noexcept;

  /**
   * @brief Parses a header from a network-order byte string.
   *
   * @param nstr Input bytes containing the encoded header.
   * @param ec Receives the parse result.
   * @return The parsed header, or a value-initialized header if parsing fails.
   */
  static header parse(std::string_view nstr, std::error_code& ec) noexcept;

  /**
   * @brief Parses a header from a caller-provided byte buffer.
   *
   * @param buf Pointer to the encoded header bytes.
   * @param len Number of available bytes in buf.
   * @param ec Receives the parse result.
   * @return The parsed header, or a value-initialized header if parsing fails.
   */
  static header parse(const void* buf, std::size_t len,
                      std::error_code& ec) noexcept;
};

}  // namespace kuap::frame

#endif  // !KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_FRAME_H_
