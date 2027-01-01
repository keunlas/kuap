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
 * Serialized as 9 bytes with multi-byte fields in network byte order.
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

  /// Serializes to a 9-byte string, or returns empty on error.
  std::string to_nstream() const;

  /// Serializes into nstr as 9 bytes and returns any error.
  std::error_code to_nstream(std::string& nstr) const;

  /**
   * @brief Serializes the header into buf.
   *
   * @return An empty code on success, std::errc::invalid_argument for a null
   *         buf, std::errc::result_out_of_range if len is too small, or
   *         std::errc::value_too_large if body_len exceeds the payload limit.
   */
  std::error_code to_nstream(void* buf, std::size_t len) const noexcept;

  /// Parses network-order bytes; returns invalid_argument if too short.
  std::error_code from_nstream(std::string_view nstr) noexcept;

  /// Parses len bytes; returns invalid_argument if buf is null or short.
  std::error_code from_nstream(const void* buf, std::size_t len) noexcept;

  /// Parses a header and reports status in ec; returns {} on failure.
  static header parse(std::string_view nstr, std::error_code& ec) noexcept;

  /// Parses buf and reports status in ec; returns {} on failure.
  static header parse(const void* buf, std::size_t len,
                      std::error_code& ec) noexcept;

  /// Check type is a valid type
  static bool is_valid_type(uint8_t t);
};

}  // namespace kuap::frame

#endif  // !KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_FRAME_H_
