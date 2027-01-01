#ifndef KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_TRANSPORT_H_
#define KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_TRANSPORT_H_

#include <asio.hpp>
#include <cstddef>
#include <functional>
#include <string>
#include <system_error>
#include <vector>

namespace kuap::net {

/// Abstract byte transport interface used by connection.
class transport_base {
 public:
  /// Completion callback receiving the operation result and byte count.
  using io_handler = std::function<void(const std::error_code&, std::size_t)>;

  /// Completion callback receiving the shutdown result.
  using shutdown_handler = std::function<void(const std::error_code&)>;

  /// Allows derived transports to be destroyed through the base pointer.
  virtual ~transport_base() = default;

  /**
   * @brief Starts an asynchronous read into caller-owned storage.
   *
   * The buffer must remain valid until the handler runs. The handler receives
   * the error code and the number of bytes read.
   */
  virtual void async_read_some(asio::mutable_buffer buffer,
                               io_handler handler) = 0;

  /**
   * @brief Writes all buffers asynchronously.
   *
   * The buffers and their underlying storage must remain valid until the
   * handler runs. The handler receives the error code and bytes written.
   */
  virtual void async_write(std::vector<asio::const_buffer> buffers,
                           io_handler handler) = 0;

  /// Asynchronously shuts down the send direction after queued output drains.
  ///
  /// For TLS transports this sends close_notify and completes once the TLS
  /// shutdown has finished or failed. The handler is always invoked
  /// asynchronously.
  virtual void async_shutdown_send(shutdown_handler handler) = 0;

  /// Cancels pending asynchronous operations without closing the transport.
  virtual void cancel() = 0;

  /// Closes the underlying transport and ignores close errors.
  virtual void close() = 0;

  /// Returns the peer address as "address:port", or an empty string.
  virtual std::string peer_addr() const = 0;
};

/// TCP socket transport.
class transport final : public transport_base {
 public:
  /// Constructs a transport that takes ownership of socket.
  explicit transport(asio::ip::tcp::socket socket);

  /// @copydoc transport_base::async_read_some
  void async_read_some(asio::mutable_buffer buffer,
                       io_handler handler) override;

  /// @copydoc transport_base::async_write
  void async_write(std::vector<asio::const_buffer> buffers,
                   io_handler handler) override;

  /// @copydoc transport_base::async_shutdown_send
  void async_shutdown_send(shutdown_handler handler) override;

  /// @copydoc transport_base::cancel
  void cancel() override;

  /// @copydoc transport_base::close
  void close() override;

  /// @copydoc transport_base::peer_addr
  std::string peer_addr() const override;

 private:
  /// Owned TCP socket.
  asio::ip::tcp::socket socket_;
  /// Peer address captured at construction.
  std::string peer_addr_;
};

}  // namespace kuap::net

#endif  // !KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_TRANSPORT_H_
