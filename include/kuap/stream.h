#ifndef KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_STREAM_H_
#define KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_STREAM_H_

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>

namespace kuap {

/**
 * @brief A KUAP stream with an identifier, textual headers, and a body.
 *
 * Header keys are unique and stored in ascending order.
 */
class stream {
 public:
  /// Map of header names to values, ordered by key.
  using header_map = std::map<std::string, std::string>;

  /// A single key-value header entry.
  using header_entry = header_map::value_type;

  /// Constructs an empty stream with the given identifier.
  stream(uint32_t id);

  /// Constructs a stream with an identifier, headers, and body.
  stream(uint32_t id, const header_map& hdrs, std::string body);

  /// Constructs a stream from serialized CRLF headers and a body.
  stream(uint32_t id, std::string_view hdrs, std::string body);

  /// Returns the stream identifier.
  uint32_t id() const noexcept;

  /// Returns the stream headers.
  const header_map& headers() const noexcept;

  /// Serializes headers in ascending key order with CRLF line endings.
  std::string headers_stream() const;

  /// Returns the stream body.
  const std::string& body() const noexcept;

  /// Inserts or replaces a header entry.
  void append_header(const header_entry& hdr);

  /// Inserts or replaces a header value by key.
  void append_header(const std::string& key, std::string value);

  /// Merges headers, replacing values with duplicate keys.
  void append_headers(header_map hdrs);

  /// Parses and merges CRLF-separated 'Key: Value' headers.
  void append_headers(std::string_view hdrs);

  /// Replaces the stream body.
  void set_body(std::string body);

  /// Appends bytes to the stream body.
  void append_body(std::string_view body);

  /// Reserves body storage for at least capacity bytes.
  void reserve_body(std::size_t capacity);

 private:
  /// Parses CRLF-separated 'Key: Value' header lines.
  static header_map parse_headers(std::string_view hdrs);

 private:
  /// Stream identifier.
  uint32_t id_;

  /// Header entries associated with the stream.
  header_map headers_;

  /// Body associated with the stream.
  std::string body_;
};

}  // namespace kuap

#endif  // !KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_STREAM_H_
