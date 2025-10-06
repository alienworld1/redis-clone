#ifndef UNICODE
#define UNICODE
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <cstdint>
#include <cstring>
#include <iostream>
#include <vector>

#include <winsock2.h>
#include <ws2tcpip.h>
#include "utils/socketio.h"

#pragma comment(lib, "Ws2_32.lib")

constexpr int maxBufferSize{4096};
constexpr int portNumber{1234};
constexpr std::size_t headerSize{4};

static void appendToBuffer(std::vector<char>& buffer, const char* data, std::size_t size) {
    buffer.insert(buffer.end(), data, data + size);
}

static int sendRequest(const SOCKET socket, const char* message, std::size_t size) {
    if (size > maxBufferSize) {
        return -1;
    }


    std::vector<char> writeBuffer;
    appendToBuffer(writeBuffer, reinterpret_cast<const char*>(&size), headerSize);
    appendToBuffer(writeBuffer, message, size);
    return SocketIO::writeAll(socket, writeBuffer.data(), static_cast<int>(writeBuffer.size()));
}

static int readResponse(SOCKET socket) {
    std::vector<char> readBuffer;
    readBuffer.resize(headerSize);
    errno = 0;

    if (const int error{SocketIO::readFull(socket, &readBuffer[0], headerSize)}) {
        if (errno == 0) {
            std::cerr << "EOF\n";
        } else {
            std::cerr << "Error reading from socket\n";
        }
        return error;
    }

    std::uint32_t messageSize{0};
    std::memcpy(&messageSize, readBuffer.data(), headerSize);

    if (messageSize > maxBufferSize) {
        std::cerr << "message too long\n";
        return -1;
    }

    readBuffer.resize(headerSize + messageSize);

    if (const int error{SocketIO::readFull(socket, &readBuffer[headerSize], static_cast<int>(messageSize))}) {
        std::cerr << "read error\n";
        return error;
    }

    const std::string message{readBuffer.data() + headerSize, messageSize};
    std::cout << "length: " << message.size() << "\n";
    std::cout << "message: " << message << "\n";
    return 0;
}

static int query(SOCKET socket, const char* message) {
    uint32_t messageSize{static_cast<uint32_t>(strlen(message))};
    if (messageSize > maxBufferSize) {
        return -1;
    }

    char writeBuffer[4 + maxBufferSize];
    std::memcpy(writeBuffer, &messageSize, 4);
    std::memcpy(writeBuffer + 4, message, messageSize);

    if (const int err{SocketIO::writeAll(socket, writeBuffer, static_cast<int>(messageSize + 4))}; err) {
        return err;
    }

    std::cout << "written data\n";

    char readBuffer[4 + maxBufferSize + 1];
    errno = 0;

    if (const int err{SocketIO::readFull(socket, readBuffer, 4)}; err) {
        std::cerr << (errno == 0 ? "EOF" : "read error") << " on socket: " << WSAGetLastError() << '\n';
        return err;
    }

    std::cout << "read data\n";

    std::memcpy(&messageSize, readBuffer, 4);
    if (messageSize > maxBufferSize) {
        std::cerr << "message size too long: " << messageSize << '\n';
        return -1;
    }

    std::cout << "message size: " << messageSize << '\n';
    messageSize = 4;

    if (const int err{SocketIO::readFull(socket, readBuffer + 4, static_cast<int>(messageSize))}; err) {
        std::cerr << "error reading from socket: " << WSAGetLastError() << '\n';
        return err;
    }

    std::cout << "read full data\n";

    std::cout << "server says: " << std::string{readBuffer + 4, messageSize} << '\n';
    return 0;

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

    const SOCKET serverSocket{socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)};
    if (serverSocket == INVALID_SOCKET) {
        std::cerr << "Socket creation failed: " << WSAGetLastError() << '\n';
        WSACleanup();
        return 1;
    }

    sockaddr_in clientService{};
    clientService.sin_family = AF_INET;
    clientService.sin_port = ntohs(portNumber);
    clientService.sin_addr.s_addr = ntohl(INADDR_LOOPBACK);

    if (const int result{connect(serverSocket, reinterpret_cast<SOCKADDR*>(&clientService), sizeof(clientService))}; result == SOCKET_ERROR) {
        std::cerr << "connection failed: " << WSAGetLastError() << '\n';
        closesocket(serverSocket);
        WSACleanup();
        return 1;
    }

    std::vector<std::string> queryList = {"hello1", "hello2", "hello3"};

    for (const auto& query : queryList) {
        if (int error{sendRequest(serverSocket, query.c_str(), query.size())}) {
            goto LDONE;
        }
    }

    for (const auto& _: queryList) {
        if (int error{readResponse(serverSocket)}) {
            goto LDONE;
        }
    }

LDONE:
    closesocket(serverSocket);
    WSACleanup();
    return 0;
}