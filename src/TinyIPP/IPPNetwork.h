/**
 * @file IPPNetwork.h
 * @brief Adapters which make the server independent of the network classes
 *
 * Arduino has no common API to accept connections: the server classes of the
 * WiFi and Ethernet libraries only have similar methods. IPPNetworkT adapts any
 * of them, and the differences are resolved at compile time.
 */
#pragma once

#include <Arduino.h>
#include <Client.h>

#include <type_traits>
#include <utility>

/// An accepted connection, which owns the client object of the network library
class IPPConnection {
 public:
  virtual ~IPPConnection() = default;
  virtual Client& client() = 0;
};

/// Source of incoming connections: implement this to support special networks
class IPPNetwork {
 public:
  virtual ~IPPNetwork() = default;
  /// Starts to listen
  virtual void begin() = 0;
  /// Stops listening, if this is supported by the network library
  virtual void end() = 0;
  /// Provides the next new connection (to be deleted by the caller) or nullptr
  virtual IPPConnection* accept() = 0;
  /// false if accept() might provide a connection that we already have
  virtual bool isNewConnections() const { return true; }
};

namespace tinyipp_detail {

template <class...>
struct MakeVoid {
  using type = void;
};

template <class T, class = void>
struct HasAccept : std::false_type {};
template <class T>
struct HasAccept<
    T, typename MakeVoid<decltype(std::declval<T&>().accept())>::type>
    : std::true_type {};

/// Servers with accept(): provides each connection once
template <class ServerT, bool = HasAccept<ServerT>::value>
struct Accept {
  using ClientT =
      typename std::decay<decltype(std::declval<ServerT&>().accept())>::type;
  static ClientT next(ServerT& server) { return server.accept(); }
};

/// Older libraries only have available()
template <class ServerT>
struct Accept<ServerT, false> {
  using ClientT =
      typename std::decay<decltype(std::declval<ServerT&>().available())>::type;
  static ClientT next(ServerT& server) { return server.available(); }
};

// end() or stop() or nothing
template <class T>
auto stopServer(T& server, int, int) -> decltype(server.end(), void()) {
  server.end();
}
template <class T>
auto stopServer(T& server, int, long) -> decltype(server.stop(), void()) {
  server.stop();
}
template <class T>
void stopServer(T&, long, long) {}

// Do not delay small packets, if the client supports this
template <class T>
auto setNoDelay(T& client, int) -> decltype(client.setNoDelay(true), void()) {
  client.setNoDelay(true);
}
template <class T>
void setNoDelay(T&, long) {}

}  // namespace tinyipp_detail

/// Connection for the indicated client class
template <class ClientT>
class IPPConnectionT : public IPPConnection {
 public:
  explicit IPPConnectionT(const ClientT& client) : client_(client) {}
  Client& client() override { return client_; }

 private:
  ClientT client_;
};

/// Network for the indicated server class, e.g. WiFiServer or EthernetServer
template <class ServerT>
class IPPNetworkT : public IPPNetwork {
  using Accept = tinyipp_detail::Accept<ServerT>;
  using ClientT = typename Accept::ClientT;

 public:
  explicit IPPNetworkT(ServerT& server) : server_(server) {}

  void begin() override { server_.begin(); }

  void end() override { tinyipp_detail::stopServer(server_, 0, 0); }

  IPPConnection* accept() override {
    ClientT client = Accept::next(server_);
    if (!client) return nullptr;
    tinyipp_detail::setNoDelay(client, 0);
    return new IPPConnectionT<ClientT>(client);
  }

  bool isNewConnections() const override {
    return tinyipp_detail::HasAccept<ServerT>::value;
  }

 private:
  ServerT& server_;
};
