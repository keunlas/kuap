#include <kuap/stream.h>

#include <cctype>
#include <cstddef>
#include <format>
#include <utility>

namespace {
std::string_view trim(std::string_view value) {
  while (!value.empty() &&
         std::isspace(static_cast<unsigned char>(value.front()))) {
    value.remove_prefix(1);
  }
  while (!value.empty() &&
         std::isspace(static_cast<unsigned char>(value.back()))) {
    value.remove_suffix(1);
  }
  return value;
}
}  // namespace

namespace kuap {

stream::stream(uint32_t id) : id_(id) {}

stream::stream(uint32_t id, const header_map& hdrs, std::string body)
    : id_(id), headers_(hdrs), body_(std::move(body)) {}

stream::stream(uint32_t id, std::string_view hdrs, std::string body)
    : stream(id, parse_headers(hdrs), std::move(body)) {}

uint32_t stream::id() const noexcept { return id_; }

const stream::header_map& stream::headers() const noexcept { return headers_; }

std::string stream::headers_stream() const {
  std::string header_text;
  for (const auto& [key, value] : headers_) {
    header_text.append(std::format("{}: {}\r\n", key, value));
  }
  return header_text;
}

const std::string& stream::body() const noexcept { return body_; }

void stream::append_header(const std::string& key, std::string value) {
  headers_.insert_or_assign(key, std::move(value));
}

void stream::append_header(const header_entry& hdr) {
  append_header(hdr.first, hdr.second);
}

void stream::append_headers(header_map hdrs) {
  headers_.merge(hdrs);
  for (auto&& [key, value] : hdrs) {
    append_header(key, std::move(value));
  }
}

void stream::append_headers(std::string_view hdrs) {
  header_map parsed = parse_headers(hdrs);
  append_headers(std::move(parsed));
}

void stream::set_body(std::string body) { body_ = std::move(body); }

void stream::append_body(std::string_view body) {
  body_.append(body.data(), body.size());
}

void stream::reserve_body(std::size_t capacity) { body_.reserve(capacity); }

stream::header_map stream::parse_headers(std::string_view hdrs) {
  header_map result;
  std::size_t offset = 0;

  while (offset < hdrs.size()) {
    const std::size_t eol = hdrs.find("\r\n", offset);
    std::string_view line;
    if (eol == std::string_view::npos) {
      line = hdrs.substr(offset);
      offset = hdrs.size();
    } else {
      line = hdrs.substr(offset, eol - offset);
      offset = eol + 2;
    }

    if (line.empty()) continue;

    const std::size_t colon = line.find(':');
    if (colon == std::string_view::npos) continue;

    const std::string_view key = trim(line.substr(0, colon));
    const std::string_view value = trim(line.substr(colon + 1));
    if (key.empty()) continue;

    result[std::string(key)] = std::string(value);
  }

  return result;
}

}  // namespace kuap
