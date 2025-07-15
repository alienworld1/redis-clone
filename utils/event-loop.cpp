//
// Created by astro on 14/7/25.
//

#include <iostream>
#include "event-loop.h"

#include <ws2tcpip.h>

void EventLoop::setSocketToNonBlocking(const SOCKET socket) {
    u_long nonBlockingMode{1};
    if (const int result{ioctlsocket(socket, FIONBIO, &nonBlockingMode)}; result != 0) {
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



