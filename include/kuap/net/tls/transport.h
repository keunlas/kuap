#ifndef KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_TLS_TRANSPORT_H_
#define KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_TLS_TRANSPORT_H_

#include <kuap/net/transport.h>

#include <asio/ssl.hpp>
#include <memory>
#include <string>

namespace kuap::net::tls {

/// TLS socket transport used by connection after the handshake succeeds.
class transport final : public kuap::net::transport_base {
 public:
  /// Completion callback receiving the TLS handshake result.
  using handshake_handler = std::function<void(const std::error_code&)>;

  /// Constructs a server transport and keeps context alive for the stream.
  transport(asio::ip::tcp::socket socket,
            std::shared_ptr<asio::ssl::context> context);

  /// Starts the server-side TLS handshake.
  void async_handshake(handshake_handler handler);

  /// @copydoc kuap::net::transport_base::async_read_some
  void async_read_some(asio::mutable_buffer buffer,
                       io_handler handler) override;

  /// @copydoc kuap::net::transport_base::async_write
  void async_write(std::vector<asio::const_buffer> buffers,
                   io_handler handler) override;

  /// @copydoc kuap::net::transport_base::async_shutdown_send
  void async_shutdown_send(shutdown_handler handler) override;

  /// @copydoc kuap::net::transport_base::cancel
  void cancel() override;

  /// @copydoc kuap::net::transport_base::close
  void close() override;

  /// @copydoc kuap::net::transport_base::peer_addr
  std::string peer_addr() const override;

 private:
  /// SSL context shared with accepted streams.
  std::shared_ptr<asio::ssl::context> context_;
  /// Peer address captured before moving the socket into the stream.
  std::string peer_addr_;
  /// Owned SSL stream.
  asio::ssl::stream<asio::ip::tcp::socket> stream_;
};

}  // namespace kuap::net::tls

#endif  // !KEUNLAS_UNIVERSAL_APPLICATION_LAYER_PROTOCOL_NET_TLS_TRANSPORT_H_
