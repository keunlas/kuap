#include <kuap/buffer.h>

#include <array>
#include <cassert>
#include <cstddef>
#include <system_error>

namespace {

std::error_code invalid_argument() {
  return std::make_error_code(std::errc::invalid_argument);
}

void initializes_default_storage() {
  kuap::buffer buf;

  assert(buf.readable() == 0);
  assert(buf.writable() == kuap::buffer::kInitialSize);
  assert(buf.prependable() == kuap::buffer::kCheapPrepend);
  assert(buf.capacity() >=
         kuap::buffer::kCheapPrepend + kuap::buffer::kInitialSize);
  assert(buf.read_data() == buf.prepend_end());
}

void initializes_custom_storage() {
  kuap::buffer buf(32);

  assert(buf.readable() == 0);
  assert(buf.writable() == 32);
  assert(buf.prependable() == kuap::buffer::kCheapPrepend);
  assert(buf.capacity() >= kuap::buffer::kCheapPrepend + 32);
}

void reuses_existing_writable_space() {
  kuap::buffer buf(32);
  const auto commit_ec = buf.commit(8);
  assert(!commit_ec);
  const char* const write_data = buf.write_data();

  const auto ec = buf.prepare(8);

  assert(!ec);
  assert(buf.write_data() == write_data);
  assert(buf.readable() == 8);
  assert(buf.writable() == 24);
}

void compacts_consumed_bytes_before_growing() {
  kuap::buffer buf(32, 64);
  for (std::size_t i = 0; i < 32; ++i) {
    buf.write_data()[i] = static_cast<char>('a' + i);
  }
  const auto commit_ec = buf.commit(32);
  const auto consume_ec = buf.consume(20);
  assert(!commit_ec);
  assert(!consume_ec);
  assert(buf.readable() == 12);
  assert(buf.prependable() == kuap::buffer::kCheapPrepend + 20);

  const auto ec = buf.prepare(20);

  assert(!ec);
  assert(buf.prependable() == kuap::buffer::kCheapPrepend);
  assert(buf.readable() == 12);
  assert(buf.writable() >= 20);
  for (std::size_t i = 0; i < 12; ++i) {
    assert(buf.read_data()[i] == static_cast<char>('a' + 20 + i));
  }
}

void grows_when_consumed_space_is_too_small() {
  kuap::buffer buf(16, 64);
  for (std::size_t i = 0; i < 16; ++i) {
    buf.write_data()[i] = static_cast<char>('a' + i);
  }
  const auto commit_ec = buf.commit(16);
  assert(!commit_ec);

  const auto ec = buf.prepare(24);

  assert(!ec);
  assert(buf.readable() == 16);
  assert(buf.prependable() == kuap::buffer::kCheapPrepend);
  assert(buf.writable() >= 24);
  for (std::size_t i = 0; i < 16; ++i) {
    assert(buf.read_data()[i] == static_cast<char>('a' + i));
  }
}

void rejects_preparation_beyond_max_size() {
  kuap::buffer buf(8, 25);
  for (std::size_t i = 0; i < 8; ++i) {
    buf.write_data()[i] = 'x';
  }
  const auto commit_ec = buf.commit(8);
  assert(!commit_ec);

  const auto ec = buf.prepare(9);

  assert(ec == invalid_argument());
  assert(buf.readable() == 8);
  assert(buf.writable() == 0);
}

void rejects_commit_beyond_writable_space() {
  kuap::buffer buf(8);

  const auto rejected_ec = buf.commit(9);
  assert(rejected_ec == invalid_argument());
  assert(buf.readable() == 0);
  assert(buf.writable() == 8);

  const auto commit_ec = buf.commit(8);
  assert(!commit_ec);
  assert(buf.readable() == 8);
  assert(buf.writable() == 0);
}

void rejects_consume_beyond_readable_bytes() {
  kuap::buffer buf(8);
  const auto commit_ec = buf.commit(8);
  assert(!commit_ec);

  const auto rejected_ec = buf.consume(9);
  assert(rejected_ec == invalid_argument());
  assert(buf.readable() == 8);
  assert(buf.prependable() == kuap::buffer::kCheapPrepend);

  const auto consume_ec = buf.consume(8);
  assert(!consume_ec);
  assert(buf.readable() == 0);
  assert(buf.prependable() == kuap::buffer::kCheapPrepend + 8);
}

void appends_binary_data_containing_nul() {
  kuap::buffer buf(4);
  const std::array<unsigned char, 6> payload{0x00, 0x41, 0x00,
                                             0xff, 0x10, 0x42};

  const auto first_ec = buf.append(payload.data(), 4);
  const auto second_ec = buf.append(payload.data() + 4, 2);
  assert(!first_ec);
  assert(!second_ec);

  assert(buf.readable() == payload.size());
  for (std::size_t i = 0; i < payload.size(); ++i) {
    assert(static_cast<unsigned char>(buf.read_data()[i]) == payload[i]);
  }
}

void clear_resets_indices_and_storage() {
  kuap::buffer buf(8, 24);
  const auto append_ec = buf.append("abc", 3);
  const auto consume_ec = buf.consume(2);
  assert(!append_ec);
  assert(!consume_ec);

  buf.clear(12, 24);

  assert(buf.readable() == 0);
  assert(buf.writable() == 12);
  assert(buf.prependable() == kuap::buffer::kCheapPrepend);
  assert(buf.read_data() == buf.prepend_end());

  const std::array<char, 20> too_large{};
  const auto rejected_ec = buf.append(too_large.data(), too_large.size());
  assert(rejected_ec == invalid_argument());
  assert(buf.readable() == 0);
}

}  // namespace

int main() {
  initializes_default_storage();
  initializes_custom_storage();
  reuses_existing_writable_space();
  compacts_consumed_bytes_before_growing();
  grows_when_consumed_space_is_too_small();
  rejects_preparation_beyond_max_size();
  rejects_commit_beyond_writable_space();
  rejects_consume_beyond_readable_bytes();
  appends_binary_data_containing_nul();
  clear_resets_indices_and_storage();
}
