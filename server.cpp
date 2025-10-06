#ifndef UNICODE
#define UNICODE
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <cstdint>
#include <cstring>
#include <iostream>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <bits/ostream.tcc>
#include "utils/socketio.h"
#include "utils/event-loop.h"

#pragma comment(lib, "Ws2_32.lib")

constexpr int maxBufferSize{4096};
constexpr int portNumber{1234};

static void readAndWrite(const SOCKET socket) {
    char readBuffer[64]{};

    if (const int bytesRead{recv(socket, readBuffer, sizeof(readBuffer) - 1, 0)}; bytesRead < 0) {
        std::cerr << "error reading from socket: " << WSAGetLastError() << '\n';
        return;
    }

    std::cout << "client says: " << readBuffer << '\n';

    constexpr char writeBuffer[]{"world"};
    send(socket, writeBuffer, sizeof(writeBuffer) - 1, 0);
}

static int oneRequest(const SOCKET socket) {
    std::cout << "reading from socket\n";

    char readBuffer[4 + maxBufferSize]{};
    errno = 0;

    if (const int err{SocketIO::readFull(socket, readBuffer, 4)}) {
        std::cerr << (errno == 0 ? "EOF": "read error") << " on socket: " << WSAGetLastError() << '\n';
        return err;
    }

    uint32_t size{0};
    std::memcpy(&size, readBuffer, 4);

    if (size > maxBufferSize) {
        std::cerr << "message size too long: " << size << '\n';
        return -1;
    }

    if (const int err{SocketIO::readFull(socket, readBuffer + 4, size)}; err) {
        std::cerr << "error reading from socket: " << WSAGetLastError() << '\n';
        return err;
    }

    std::cout << "client says: " << readBuffer + 4 << '\n';

    constexpr char reply[]{"world"};
    char writeBuffer[4 + sizeof(reply)]{};

    size = std::size(reply) - 1;
    std::memcpy(writeBuffer, &size, 4);
    std::memcpy(writeBuffer + 4, &reply, size);
    return SocketIO::writeAll(socket, writeBuffer, static_cast<int>(size + 4));
}

int main() {
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        std::cerr << "WSAStartup failed: " << WSAGetLastError() << '\n';
        return 1;
    }

    if (LOBYTE(wsaData.wVersion) != 2 || HIBYTE(wsaData.wVersion) != 2) {
        std::cerr << "Version 2.2 of Winsock not available.\n";
        WSACleanup();
        return 1;
    }
    std::cout << "Winsock initialized successfully.\n";

    const SOCKET listenSocket{socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)};

    if (listenSocket == INVALID_SOCKET) {
        std::cerr << "socket creation failed with error: " << WSAGetLastError() << '\n';
        WSACleanup();
        return 1;
    }

    constexpr int value{1};
    setsockopt(listenSocket, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&value), sizeof(value));

    sockaddr_in service{};
    service.sin_family = AF_INET;
    service.sin_port = htons(portNumber);
    service.sin_addr.s_addr = htonl(INADDR_ANY);

    if (const int bindResult{bind(listenSocket, reinterpret_cast<SOCKADDR *>(&service), sizeof(service))}; bindResult == SOCKET_ERROR) {
        std::cerr << "bind failed with error: " << WSAGetLastError() << '\n';
        closesocket(listenSocket);
        WSACleanup();
        return 1;
    }

    if (listen(listenSocket, SOMAXCONN) == SOCKET_ERROR) {
        std::cerr << "listen failed with error: " << WSAGetLastError() << '\n';
    }

    std::vector<EventLoop::Connection*> clientConnections{};

    // the event loop
    std::vector<WSAPOLLFD> pollArgs{};
    EventLoop::setSocketToNonBlocking(listenSocket);

    while (true) {
        // step 1 - prepare the arguments of the poll
        pollArgs.clear();

        WSAPOLLFD clientPollArgs{listenSocket, POLLIN, 0};
        pollArgs.push_back(clientPollArgs);

        for (EventLoop::Connection* clientConnection : clientConnections) {
            if (!clientConnection) {
                continue;
            }
            std::cout << "client connected\n";

            WSAPOLLFD clientPollArg{clientConnection->socket, 0, 0};

            if (clientConnection->wantsRead) {
                std::cout << "client wants read\n";
                clientPollArg.events |= POLLIN;
            }
            if (clientConnection->wantsWrite) {
                std::cout << "client wants write\n";
                clientPollArg.events |= POLLOUT;
            }

            pollArgs.push_back(clientPollArg);
        }

        // step 2 - poll the sockets
        std::cout << "PollArg events: " << pollArgs.size() << '\n';
        const int pollResult{WSAPoll(pollArgs.data(), pollArgs.size(), -1)};
        std::cerr << "pollResult: " << pollResult << '\n';

        if (pollResult == SOCKET_ERROR && errno == EINTR) {
            // this is not an error, it means the poll was interrupted by a signal
            // retry
            continue;
        }

        if (pollResult == SOCKET_ERROR) {
            std::cerr << "error polling sockets: " << WSAGetLastError() << '\n';
            std::exit(EXIT_FAILURE);
        }

        // handle the listening sockets
        if (pollArgs[0].revents) {
            if (EventLoop::Connection* newConnection{EventLoop::handleAccept(listenSocket)}) {
                // add the new connection to the list of client connections
                std::cout << "adding new connection: " << newConnection->socket <<"\n";
                if (clientConnections.size() <= newConnection->socket) {
                    clientConnections.resize(newConnection->socket + 1, nullptr);
                }
                clientConnections[newConnection->socket] = newConnection;
            }
        }

        // handle the connection sockets
        for (std::size_t i{1}; i < pollArgs.size(); ++i) {
            const auto ready{pollArgs[i].revents};
            EventLoop::Connection* connection{clientConnections[pollArgs[i].fd]};

            std::cout << "handling connection sockets: " << ready << "\n";

            if (ready & POLLIN) {
                std::cout << "handling reads\n";
                EventLoop::handleRead(connection);
            }
            if (ready & POLLOUT) {
                std::cout << "handling writes\n";
                EventLoop::handleWrite(connection);
            }

            // close the socket on error, or if the app wants to close it
            if ((ready & POLLERR) || connection->wantsClose) {
                closesocket(connection->socket);
                clientConnections[connection->socket] = nullptr;
                delete connection;
            }

        }

    }

    closesocket(listenSocket);
    WSACleanup();
    return 0;
}
