#include <kuap/frame.h>

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <system_error>

namespace {

std::error_code invalid_argument() {
  return std::make_error_code(std::errc::invalid_argument);
}

void serializes_documented_data_header() {
  const kuap::frame::header header{5, KUAP_TYPE_DATA, KUAP_FLAG_END_STREAM, 1};
  const std::array<unsigned char, KUAP_FRAME_HEADER_LENGTH> expected{
      0x00, 0x00, 0x05, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01};
  std::array<unsigned char, KUAP_FRAME_HEADER_LENGTH> actual{};

  const auto ec = header.to_nstream(actual.data(), actual.size());
  const std::string serialized = header.to_nstream();

  assert(!ec);
  assert(actual == expected);
  assert(serialized ==
         std::string(reinterpret_cast<const char*>(expected.data()),
                     expected.size()));
}

void serializes_big_endian_fields() {
  const kuap::frame::header header{0x123456, 0x7a, 0xa5, 0x89abcdef};
  const std::array<unsigned char, KUAP_FRAME_HEADER_LENGTH> expected{
      0x12, 0x34, 0x56, 0x7a, 0xa5, 0x89, 0xab, 0xcd, 0xef};
  std::array<unsigned char, KUAP_FRAME_HEADER_LENGTH> actual{};

  const auto ec = header.to_nstream(actual.data(), actual.size());
  assert(!ec);
  assert(actual == expected);
}

void serializes_boundary_values() {
  const kuap::frame::header smallest{0, KUAP_TYPE_PING, 0, 0};
  const std::array<unsigned char, KUAP_FRAME_HEADER_LENGTH> expected_smallest{
      0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00};
  std::array<unsigned char, KUAP_FRAME_HEADER_LENGTH> actual{};

  const auto smallest_ec = smallest.to_nstream(actual.data(), actual.size());
  assert(!smallest_ec);
  assert(actual == expected_smallest);

  const kuap::frame::header one{1, KUAP_TYPE_DATA, 0, 1};
  const std::array<unsigned char, KUAP_FRAME_HEADER_LENGTH> expected_one{
      0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01};

  const auto one_ec = one.to_nstream(actual.data(), actual.size());
  assert(!one_ec);
  assert(actual == expected_one);

  const kuap::frame::header largest{KUAP_FRAME_PAYLOAD_MAX_SIZE, 0xff, 0xff,
                                    0xffffffffU};
  const std::array<unsigned char, KUAP_FRAME_HEADER_LENGTH> expected_largest{
      0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};

  const auto largest_ec = largest.to_nstream(actual.data(), actual.size());
  assert(!largest_ec);
  assert(actual == expected_largest);
}

void writes_only_the_fixed_header_into_longer_buffers() {
  const kuap::frame::header header{5, KUAP_TYPE_DATA, 1, 7};
  std::array<unsigned char, KUAP_FRAME_HEADER_LENGTH + 2> actual{0xaa, 0xbb};
  actual[KUAP_FRAME_HEADER_LENGTH] = 0xcc;
  actual[KUAP_FRAME_HEADER_LENGTH + 1] = 0xdd;

  const auto ec = header.to_nstream(actual.data(), actual.size());
  assert(!ec);

  assert(actual[KUAP_FRAME_HEADER_LENGTH] == 0xcc);
  assert(actual[KUAP_FRAME_HEADER_LENGTH + 1] == 0xdd);
}

void rejects_null_serialization_buffer() {
  const kuap::frame::header header{0, KUAP_TYPE_PING, 0, 1};

  const auto ec = header.to_nstream(nullptr, KUAP_FRAME_HEADER_LENGTH);

  assert(ec == invalid_argument());
}

void rejects_short_serialization_buffer() {
  const kuap::frame::header header{0, KUAP_TYPE_PING, 0, 1};
  std::array<unsigned char, KUAP_FRAME_HEADER_LENGTH - 1> actual{};

  const auto ec = header.to_nstream(actual.data(), actual.size());

  assert(ec == std::make_error_code(std::errc::result_out_of_range));
}

void rejects_body_larger_than_protocol_limit() {
  const kuap::frame::header header{KUAP_FRAME_PAYLOAD_MAX_SIZE + 1,
                                   KUAP_TYPE_DATA, 0, 1};
  std::array<unsigned char, KUAP_FRAME_HEADER_LENGTH> actual{};

  const auto ec = header.to_nstream(actual.data(), actual.size());
  const std::string serialized = header.to_nstream();
  std::string serialized_buffer;
  const auto buffer_ec = header.to_nstream(serialized_buffer);

  assert(ec == std::make_error_code(std::errc::value_too_large));
  assert(serialized.empty());
  assert(buffer_ec == std::make_error_code(std::errc::value_too_large));
}

void parses_big_endian_fields_from_pointer() {
  const std::array<unsigned char, KUAP_FRAME_HEADER_LENGTH> bytes{
      0x12, 0x34, 0x56, 0x7a, 0xa5, 0x89, 0xab, 0xcd, 0xef};
  kuap::frame::header header{};

  const auto ec = header.from_nstream(bytes.data(), bytes.size());

  assert(!ec);
  assert(header.body_len == 0x123456);
  assert(header.type == 0x7a);
  assert(header.flags == 0xa5);
  assert(header.stream_id == 0x89abcdefU);
}

void parses_big_endian_fields_from_string_view() {
  const std::string bytes("\x00\x00\x05\x00\x01\x00\x00\x00\x01", 9);
  kuap::frame::header header{};

  const auto ec = header.from_nstream(std::string_view(bytes));

  assert(!ec);
  assert(header.body_len == 5);
  assert(header.type == KUAP_TYPE_DATA);
  assert(header.flags == KUAP_FLAG_END_STREAM);
  assert(header.stream_id == 1);
}

void ignores_trailing_bytes_when_parsing() {
  const std::array<unsigned char, KUAP_FRAME_HEADER_LENGTH + 2> bytes{
      0xff, 0xff, 0xff, 0x03, 0x00, 0xff, 0xff, 0xff, 0xff, 0xaa, 0xbb};
  kuap::frame::header header{};

  const auto ec = header.from_nstream(bytes.data(), bytes.size());
  assert(!ec);

  assert(header.body_len == KUAP_FRAME_PAYLOAD_MAX_SIZE);
  assert(header.type == KUAP_TYPE_PONG);
  assert(header.flags == 0);
  assert(header.stream_id == 0xffffffffU);
}

void rejects_null_or_short_deserialization_input() {
  kuap::frame::header header{};
  std::array<unsigned char, KUAP_FRAME_HEADER_LENGTH - 1> short_bytes{};

  const auto null_ec = header.from_nstream(nullptr, KUAP_FRAME_HEADER_LENGTH);
  const auto short_ec =
      header.from_nstream(short_bytes.data(), short_bytes.size());
  const auto empty_ec = header.from_nstream(std::string_view());
  const auto text_ec = header.from_nstream(std::string_view("short"));
  assert(null_ec == invalid_argument());
  assert(short_ec == invalid_argument());
  assert(empty_ec == invalid_argument());
  assert(text_ec == invalid_argument());
}

void parse_returns_header_and_reports_status() {
  const std::string valid("\x00\x00\x05\x00\x01\x00\x00\x00\x01", 9);
  std::error_code ec = std::make_error_code(std::errc::invalid_argument);

  const auto parsed = kuap::frame::header::parse(valid, ec);

  assert(!ec);
  assert(parsed.body_len == 5);
  assert(parsed.type == KUAP_TYPE_DATA);
  assert(parsed.flags == KUAP_FLAG_END_STREAM);
  assert(parsed.stream_id == 1);

  const auto failed = kuap::frame::header::parse("short", ec);

  assert(ec == invalid_argument());
  assert(failed.body_len == 0);
  assert(failed.type == 0);
  assert(failed.flags == 0);
  assert(failed.stream_id == 0);
}

void validates_known_frame_types() {
  assert(kuap::frame::header::is_valid_type(KUAP_TYPE_DATA));
  assert(kuap::frame::header::is_valid_type(KUAP_TYPE_HEADER));
  assert(kuap::frame::header::is_valid_type(KUAP_TYPE_PING));
  assert(kuap::frame::header::is_valid_type(KUAP_TYPE_PONG));
  assert(!kuap::frame::header::is_valid_type(0x04));
  assert(!kuap::frame::header::is_valid_type(0x7f));
  assert(!kuap::frame::header::is_valid_type(0xff));
}

}  // namespace

int main() {
  serializes_documented_data_header();
  serializes_big_endian_fields();
  serializes_boundary_values();
  writes_only_the_fixed_header_into_longer_buffers();
  rejects_null_serialization_buffer();
  rejects_short_serialization_buffer();
  rejects_body_larger_than_protocol_limit();
  parses_big_endian_fields_from_pointer();
  parses_big_endian_fields_from_string_view();
  ignores_trailing_bytes_when_parsing();
  rejects_null_or_short_deserialization_input();
  parse_returns_header_and_reports_status();
  validates_known_frame_types();
}
