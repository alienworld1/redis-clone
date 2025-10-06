//
// Created by astro on 14/7/25.
//

#include <iostream>
#include "event-loop.h"

#include <cassert>
#include <cstring>
#include <ws2tcpip.h>

constexpr int MaxBufferSize{32 << 20};

static void appendToBuffer(std::vector<uint8_t>& buffer, const uint8_t* data, std::size_t size) {
    buffer.insert(buffer.end(), data, data + size);
}

static void consumeFromBuffer(std::vector<uint8_t>& buffer, const std::ptrdiff_t size) {
    buffer.erase(buffer.begin(), buffer.begin() + size);
}

void EventLoop::setSocketToNonBlocking(const SOCKET socket) {
    u_long nonBlockingMode{1};
    if (const int result{ioctlsocket(socket, FIONBIO, &nonBlockingMode)}; result != NO_ERROR) {
        std::cerr << "failed to set socket to non-blocking mode: " << result << '\n';
    }
    // TODO: handle errno
}

EventLoop::Connection *EventLoop::handleAccept(SOCKET listenSocket) {
    // accept a new connection
    sockaddr_in clientAddr{};
    socklen_t clientAddrLen = sizeof(clientAddr);
    const SOCKET clientSocket{accept(listenSocket, reinterpret_cast<sockaddr *>(&clientAddr), &clientAddrLen)};

    if (clientSocket == INVALID_SOCKET) {
        std::cerr << "failed to accept connection: " << WSAGetLastError() << '\n';
        return nullptr;
    }

    setSocketToNonBlocking(clientSocket);

    const auto connection{new Connection{}};
    connection->socket = clientSocket;
    connection->wantsRead = true; // read the first request
    return connection;
}

void EventLoop::handleRead(Connection *connection) {
    uint8_t buffer[64 * 1024]{};
    const int bytesRead{recv(connection->socket, reinterpret_cast<char*>(buffer), sizeof(buffer), 0)};

    if (bytesRead == SOCKET_ERROR) {
        // handle io error or EOF
        connection->wantsClose = true;
        return;
    }

    appendToBuffer(connection->incomingBuffer, buffer, bytesRead);
    tryOneRequest(connection);

    // if there's a response, transition to response state
    if (!connection->outgoingBuffer.empty()) {
        std::cout << "transitioning to write state\n";
        connection->wantsRead = false;
        connection->wantsWrite = true;
    } // else, connection is still in reading state
}

bool EventLoop::tryOneRequest(Connection *connection) {
    constexpr int HeaderSize{4};

    // protocol - message header
    if (connection->incomingBuffer.size() < HeaderSize) {
        // should read more and try again
        return false;
    }

    uint32_t messageLength{0};
    std::memcpy(&messageLength, connection->incomingBuffer.data(), 4);

    // protocol error, so close the connection
    if (messageLength > MaxBufferSize) {
        connection->wantsClose = true;
        return false;
    }

    std::cout << "length: " << messageLength << '\n';

    // protocol - message body
    if (HeaderSize + messageLength > connection->incomingBuffer.size()) {
        // should read more and try again
        return false;
    }

    const uint8_t* request{&connection->incomingBuffer[HeaderSize]};
    std::cout << "message: " << std::string{reinterpret_cast<const char*>(request), messageLength} << '\n';

    // process the parsed request
    // here, it's just an echo
    appendToBuffer(connection->outgoingBuffer, reinterpret_cast<const uint8_t*>(&messageLength), HeaderSize);
    appendToBuffer(connection->outgoingBuffer, request, HeaderSize + messageLength);

    // remove the message from the incoming buffer
    consumeFromBuffer(connection->incomingBuffer, HeaderSize + messageLength);
    return true;
}

void EventLoop::handleWrite(Connection *connection) {
    assert(!connection->outgoingBuffer.empty());

    const int bytesSent{
        send(connection->socket, reinterpret_cast<const char *>(connection->outgoingBuffer.data()),
             static_cast<int>(connection->outgoingBuffer.size()), 0)
    };

    if (bytesSent == SOCKET_ERROR) {
        connection->wantsClose = true;
        return;
    }

    // data is written, so remove it from outgoing
    consumeFromBuffer(connection->outgoingBuffer, bytesSent);

    // if all data is written, transition to request state
    // else stay in response state
    if (connection->outgoingBuffer.empty()) {
        connection->wantsRead = true;
        connection->wantsWrite = false;
    }
}






