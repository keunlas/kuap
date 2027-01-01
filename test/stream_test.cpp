#include <kuap/stream.h>

#include <cassert>
#include <cstdint>
#include <string>
#include <string_view>

namespace {

void constructs_empty_stream() {
  const kuap::stream value(42);

  assert(value.id() == 42);
  assert(value.headers().empty());
  assert(value.body().empty());
  assert(value.headers_stream().empty());
}

void constructs_stream_with_headers_and_body() {
  const kuap::stream::header_map headers{{"z-last", "last"},
                                         {"a-first", "first"}};
  const kuap::stream value(7, headers, "payload");

  assert(value.id() == 7);
  assert(value.headers() == headers);
  assert(value.body() == "payload");
}

void serializes_headers_in_ascending_key_order() {
  kuap::stream value(1);
  value.append_header("z-key", "last");
  value.append_header("a-key", "first");
  value.append_header("m-key", "middle");

  assert(value.headers_stream() ==
         "a-key: first\r\nm-key: middle\r\nz-key: last\r\n");
}

void replaces_duplicate_headers_with_last_value() {
  kuap::stream value(1);
  value.append_header("x-test", "one");
  value.append_header("x-test", "two");
  value.append_header(kuap::stream::header_entry{"x-test", "three"});

  assert(value.headers().size() == 1);
  assert(value.headers().at("x-test") == "three");
}

void keeps_header_keys_case_sensitive() {
  kuap::stream value(1);
  value.append_header("X-Key", "upper");
  value.append_header("x-key", "lower");

  assert(value.headers().size() == 2);
  assert(value.headers().at("X-Key") == "upper");
  assert(value.headers().at("x-key") == "lower");
  assert(value.headers_stream() == "X-Key: upper\r\nx-key: lower\r\n");
}

void parses_colons_empty_values_and_surrounding_whitespace() {
  kuap::stream value(
      1, "  alpha  :  one:two:three  \r\nempty:   \r\n\ttabs\t:\t value \t\r\n",
      "");

  assert(value.headers().size() == 3);
  assert(value.headers().at("alpha") == "one:two:three");
  assert(value.headers().at("empty").empty());
  assert(value.headers().at("tabs") == "value");
}

void ignores_empty_colonless_and_empty_key_lines() {
  kuap::stream value(1);

  value.append_headers("\r\nno-colon\r\n : empty-key\r\nvalid: yes\r\n   \r\n");

  assert(value.headers().size() == 1);
  assert(value.headers().at("valid") == "yes");
}

void requires_crlf_to_terminate_each_header_line() {
  kuap::stream missing_crlf(1);
  missing_crlf.append_headers("valid: yes\r\nmissing: no");

  assert(missing_crlf.headers().size() == 1);
  assert(missing_crlf.headers().at("valid") == "yes");

  kuap::stream lf_only(2);
  lf_only.append_headers("valid: yes\r\ninvalid: one\ntwo: three\r\n");

  assert(lf_only.headers().size() == 1);
  assert(lf_only.headers().at("valid") == "yes");
}

void duplicate_keys_in_wire_headers_use_last_value() {
  kuap::stream value(1, "Key: one\r\nkey: lower\r\nKey: two\r\n", "");

  assert(value.headers().size() == 2);
  assert(value.headers().at("Key") == "two");
  assert(value.headers().at("key") == "lower");
}

void merges_headers_from_multiple_wire_chunks() {
  kuap::stream value(1, "a: one\r\nb: two\r\n", "");

  value.append_headers("b: twenty\r\nc: three\r\n");

  assert(value.headers().size() == 3);
  assert(value.headers().at("a") == "one");
  assert(value.headers().at("b") == "twenty");
  assert(value.headers().at("c") == "three");
}

void merges_header_maps_replacing_duplicate_keys() {
  kuap::stream value(1);
  value.append_header("keep", "original");
  value.append_header("replace", "old");
  const kuap::stream::header_map incoming{{"replace", "new"}, {"add", "x"}};

  value.append_headers(incoming);

  assert(value.headers().size() == 3);
  assert(value.headers().at("keep") == "original");
  assert(value.headers().at("replace") == "new");
  assert(value.headers().at("add") == "x");
}

void replaces_body() {
  kuap::stream value(1, "", "old body");

  value.set_body("new body");

  assert(value.body() == "new body");
}

void appends_binary_body_bytes_in_order() {
  kuap::stream value(1);
  const std::string first("a\0b", 3);
  const std::string second("\xff\0z", 3);

  value.append_body(first);
  value.append_body(second);

  assert(value.body().size() == 6);
  assert(value.body() == first + second);
}

void reserves_body_storage_without_changing_content() {
  kuap::stream value(1, "", "body");

  value.reserve_body(256);

  assert(value.body().capacity() >= 256);
  assert(value.body() == "body");
}

}  // namespace

int main() {
  constructs_empty_stream();
  constructs_stream_with_headers_and_body();
  serializes_headers_in_ascending_key_order();
  replaces_duplicate_headers_with_last_value();
  keeps_header_keys_case_sensitive();
  parses_colons_empty_values_and_surrounding_whitespace();
  ignores_empty_colonless_and_empty_key_lines();
  requires_crlf_to_terminate_each_header_line();
  duplicate_keys_in_wire_headers_use_last_value();
  merges_headers_from_multiple_wire_chunks();
  merges_header_maps_replacing_duplicate_keys();
  replaces_body();
  appends_binary_body_bytes_in_order();
  reserves_body_storage_without_changing_content();
}
