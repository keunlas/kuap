#include <kuap/frame.h>

namespace kuap::frame {

static bool is_valid_type(uint8_t t) {
  switch (t) {
    case KUAP_TYPE_DATA:
    case KUAP_TYPE_HEADER:
    case KUAP_TYPE_PING:
    case KUAP_TYPE_PONG:
      return true;

    default:
      break;
  }
  return false;
}

std::string header::to_nstream() const {
  std::string nstr;
  const auto ec = to_nstream(nstr);
  if (ec) return {};
  return nstr;
}

std::error_code header::to_nstream(std::string& nstr) const {
  nstr.resize(KUAP_FRAME_HEADER_LENGTH);
  return to_nstream(nstr.data(), nstr.size());
}

std::error_code header::to_nstream(void* buf, std::size_t len) const noexcept {
  if (buf == nullptr) {
    return std::make_error_code(std::errc::invalid_argument);
  }
  if (len < KUAP_FRAME_HEADER_LENGTH) {
    return std::make_error_code(std::errc::result_out_of_range);
  }
  if (body_len > KUAP_FRAME_PAYLOAD_MAX_SIZE) {
    return std::make_error_code(std::errc::value_too_large);
  }
  uint8_t* ns = static_cast<uint8_t*>(buf);
  ns[0] = static_cast<uint8_t>((body_len & 0x00ff0000) >> 16);
  ns[1] = static_cast<uint8_t>((body_len & 0x0000ff00) >> 8);
  ns[2] = static_cast<uint8_t>((body_len & 0x000000ff) >> 0);
  ns[3] = static_cast<uint8_t>(type);
  ns[4] = static_cast<uint8_t>(flags);
  ns[5] = static_cast<uint8_t>((stream_id & 0xff000000) >> 24);
  ns[6] = static_cast<uint8_t>((stream_id & 0x00ff0000) >> 16);
  ns[7] = static_cast<uint8_t>((stream_id & 0x0000ff00) >> 8);
  ns[8] = static_cast<uint8_t>((stream_id & 0x000000ff) >> 0);
  return {};
}

std::error_code header::from_nstream(std::string_view nstr) noexcept {
  return from_nstream(nstr.data(), nstr.size());
}

std::error_code header::from_nstream(const void* buf,
                                     std::size_t len) noexcept {
  if (buf == nullptr || len < KUAP_FRAME_HEADER_LENGTH) {
    return std::make_error_code(std::errc::invalid_argument);
  }
  const uint8_t* ns = static_cast<const uint8_t*>(buf);
  body_len = (static_cast<uint32_t>(ns[0]) << 16) |
             (static_cast<uint32_t>(ns[1]) << 8) |
             (static_cast<uint32_t>(ns[2]));
  type = ns[3];
  flags = ns[4];
  stream_id = (static_cast<uint32_t>(ns[5]) << 24) |
              (static_cast<uint32_t>(ns[6]) << 16) |
              (static_cast<uint32_t>(ns[7]) << 8) |
              (static_cast<uint32_t>(ns[8]));
  return {};
}

header header::parse(std::string_view nstr, std::error_code& ec) noexcept {
  return parse(nstr.data(), nstr.size(), ec);
}

header header::parse(const void* buf, std::size_t len,
                     std::error_code& ec) noexcept {
  header hdr{};
  ec = hdr.from_nstream(buf, len);
  return hdr;
}

bool header::is_valid_type(uint8_t type) {
  return type == KUAP_TYPE_DATA || type == KUAP_TYPE_HEADER ||
         type == KUAP_TYPE_PING || type == KUAP_TYPE_PONG;
}

}  // namespace kuap::frame
