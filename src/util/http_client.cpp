#include "http_client.h"
#include "string_utils.h"
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <sstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace glia::util::http {

namespace {
constexpr size_t kLargestResponse = 256 * 1024 * 1024;

#ifdef _WIN32
using Socket = SOCKET;
const Socket kNoSocket = INVALID_SOCKET;
void closeSocket(Socket socket) { closesocket(socket); }
std::string lastError() { const auto result = "error " + std::to_string(WSAGetLastError()); return result; }

// Winsock is started once, for as long as glia runs.
std::string startSockets() {
    static const int started = [] {
        WSADATA data;
        const int result = WSAStartup(MAKEWORD(2, 2), &data);
        return result;
    }();
    return started == 0 ? "" : "Unable to start Windows sockets: error " + std::to_string(started);
}

void setTimeouts(Socket socket, int milliseconds) {
    const DWORD value = static_cast<DWORD>(milliseconds);
    setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&value), sizeof(value));
    setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&value), sizeof(value));
}
#else
using Socket = int;
const Socket kNoSocket = -1;
void closeSocket(Socket socket) { close(socket); }
std::string lastError() { const auto result = std::strerror(errno); return result; }
std::string startSockets() { const auto result = ""; return result; }

void setTimeouts(Socket socket, int milliseconds) {
    timeval value{};
    value.tv_sec = milliseconds / 1000;
    value.tv_usec = (milliseconds % 1000) * 1000;
    setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &value, sizeof(value));
    setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, &value, sizeof(value));
}
#endif

// Closes the socket when it goes.
class Connection {
public:
    Connection() = default;
    ~Connection() {
        if (m_socket != kNoSocket) closeSocket(m_socket);
    }
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    std::string open(const Request& request) {
        addrinfo hints{};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        addrinfo* found = nullptr;
        const std::string port = std::to_string(request.port);
        const int resolved = getaddrinfo(request.host.c_str(), port.c_str(), &hints, &found);
        if (resolved != 0) return "Unable to find " + request.host;
        const std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> addresses(found, freeaddrinfo);
        std::string why = "No address for " + request.host;
        for (const addrinfo* address = addresses.get(); address; address = address->ai_next) {
            const Socket socket = ::socket(address->ai_family, address->ai_socktype, address->ai_protocol);
            if (socket == kNoSocket) {
                why = lastError();
                continue;
            }
            setTimeouts(socket, request.timeoutMs);
            if (connect(socket, address->ai_addr, static_cast<int>(address->ai_addrlen)) == 0) {
                m_socket = socket;
                return "";
            }
            why = lastError();
            closeSocket(socket);
        }
        return "Unable to connect to " + request.host + ":" + port + ": " + why;
    }

    std::string write(const std::string& data) {
        size_t sent = 0;
        while (sent < data.size()) {
            const auto chunk = ::send(m_socket, data.data() + sent, static_cast<int>(data.size() - sent), 0);
            if (chunk <= 0) return "The request couldn't be sent: " + lastError();
            sent += static_cast<size_t>(chunk);
        }
        return "";
    }

    // Until the server closes the connection, or has sent what it said it would.
    std::string readAll(std::string& data) {
        char buffer[16384];
        while (data.size() < kLargestResponse) {
            const auto got = recv(m_socket, buffer, static_cast<int>(sizeof(buffer)), 0);
            if (got == 0) return "";
            if (got < 0) return data.empty() ? "No answer: " + lastError() : "";
            data.append(buffer, static_cast<size_t>(got));
            if (complete(data)) return "";
        }
        return "The answer is too large";
    }

private:
    static bool complete(const std::string& data) {
        const size_t end = data.find("\r\n\r\n");
        if (end == std::string::npos) return false;
        const std::string head = toLower(data.substr(0, end));
        const size_t at = head.find("\r\ncontent-length:");
        if (at == std::string::npos) return false;
        const size_t length = std::strtoull(head.c_str() + at + 17, nullptr, 10);
        return data.size() >= end + 4 + length;
    }

    Socket m_socket = kNoSocket;
};

std::string decodeChunked(const std::string& body) {
    std::string out;
    size_t at = 0;
    while (at < body.size()) {
        const size_t line = body.find("\r\n", at);
        if (line == std::string::npos) break;
        const size_t size = std::strtoull(body.substr(at, line - at).c_str(), nullptr, 16);
        if (size == 0) break;
        out += body.substr(line + 2, size);
        at = line + 2 + size + 2;
    }
    return out;
}
}

Response send(const Request& request) {
    Response response;
    response.problem = startSockets();
    if (!response.problem.empty()) return response;
    Connection connection;
    response.problem = connection.open(request);
    if (!response.problem.empty()) return response;

    std::ostringstream text;
    text << request.method << " " << request.path << " HTTP/1.1\r\n";
    text << "Host: " << request.host << ":" << request.port << "\r\n";
    text << "Connection: close\r\n";
    for (const auto& [name, value] : request.headers) text << name << ": " << value << "\r\n";
    text << "Content-Length: " << request.body.size() << "\r\n\r\n" << request.body;
    response.problem = connection.write(text.str());
    if (!response.problem.empty()) return response;

    std::string data;
    response.problem = connection.readAll(data);
    if (!response.problem.empty()) return response;
    const size_t end = data.find("\r\n\r\n");
    if (data.compare(0, 5, "HTTP/") != 0 || end == std::string::npos) {
        response.problem = "The server's answer isn't HTTP";
        return response;
    }
    const size_t space = data.find(' ');
    response.status = std::atoi(data.c_str() + space + 1);
    const std::string head = toLower(data.substr(0, end));
    response.body = data.substr(end + 4);
    if (head.find("\r\ntransfer-encoding: chunked") != std::string::npos) response.body = decodeChunked(response.body);
    return response;
}

}
