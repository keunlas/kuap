#ifndef KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_STREAM_H_
#define KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_STREAM_H_

#include <cstdint>
#include <map>
#include <string>
#include <string_view>

namespace kuap {

/**
 * @brief A KUAP stream with an identifier, textual headers, and a body.
 *
 * Header keys are unique and stored in ascending order. The body is stored as a
 * std::string and is empty until data is assigned or appended.
 */
class stream {
 public:
  /// Map of header names to values, ordered by key.
  using header_map = std::map<std::string, std::string>;

  /// A single key-value header entry.
  using header_entry = header_map::value_type;

  /**
   * @brief Constructs an empty stream with the given identifier.
   *
   * @param id Stream identifier.
   */
  stream(uint32_t id);

  /**
   * @brief Constructs a stream from an identifier, headers, and a body.
   *
   * @param id Stream identifier.
   * @param hdrs Initial headers.
   * @param body Initial body contents.
   */
  stream(uint32_t id, const header_map& hdrs, std::string body);

  /**
   * @brief Constructs a stream from an identifier, serialized headers, and a
   *        body.
   *
   * @param id Stream identifier.
   * @param hdrs Header text containing 'Key: Value' entries separated by CRLF.
   * @param body Initial body contents.
   */
  stream(uint32_t id, std::string_view hdrs, std::string body);

  /**
   * @brief Returns the stream identifier.
   *
   * @return Stream identifier.
   */
  uint32_t id() const noexcept;

  /**
   * @brief Returns the stream headers.
   *
   * @return Constant reference to the header map.
   */
  const header_map& headers() const noexcept;

  /**
   * @brief Returns the stream body.
   *
   * @return Constant reference to the body string.
   */
  const std::string& body() const noexcept;

  /**
   * @brief Serializes all headers in 'Key: Value' format.
   *
   * Each header is followed by CRLF and headers are emitted in ascending key
   * order.
   *
   * @return Serialized header text.
   */
  std::string headers_stream() const;

  /**
   * @brief Inserts a header entry or replaces an existing value.
   *
   * @param hdr Header entry to insert or assign.
   */
  void append_header(const header_entry& hdr);

  /**
   * @brief Inserts a header or replaces an existing value.
   *
   * @param key Header name.
   * @param value Header value.
   */
  void append_header(const std::string& key, std::string value);

  /**
   * @brief Merges header entries into the stream.
   *
   * Incoming values replace existing values with the same key.
   *
   * @param hdrs Header entries to merge.
   */
  void append_headers(header_map hdrs);

  /**
   * @brief Parses and merges header text into the stream.
   *
   * @param hdrs Header text containing 'Key: Value' entries separated by CRLF.
   */
  void append_headers(std::string_view hdrs);

  /**
   * @brief Replaces the stream body.
   *
   * @param body New body contents.
   */
  void set_body(std::string body);

  /**
   * @brief Appends bytes to the stream body.
   *
   * @param body Bytes to append.
   */
  void append_body(std::string_view body);

 private:
  /**
   * @brief Parses 'Key: Value' header text into a map.
   *
   * Entries are separated by CRLF. Surrounding whitespace is trimmed from keys
   * and values. Empty lines, lines without a colon, and entries with empty
   * keys are ignored. If a key appears more than once, the last value wins.
   *
   * @param hdrs Header text to parse.
   * @return Map containing the parsed headers.
   */
  static header_map parse_headers(std::string_view hdrs);

  /// Stream identifier.
  uint32_t id_;

  /// Header entries associated with the stream.
  header_map headers_;

  /// Body associated with the stream.
  std::string body_;
};

}  // namespace kuap

#endif  // !KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_STREAM_H_
